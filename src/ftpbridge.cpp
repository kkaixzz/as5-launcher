#include "ftpbridge.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <string>
#include <vector>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/stat.h>
#include <orbis/libkernel.h>
#include <mutex>

namespace ftpbridge {
static const char* HOST_FILE = "/data/AS5/ftp/host.txt";
static const char* DB_FILE = "/data/AS5/ftp/app.db";
static const char* TMP_FILE = "/data/AS5/ftp/app.db.tmp";
static const int FTP_PORT = 2121;
static const size_t MAX_DB = 16u * 1024u * 1024u;

std::string host() {
    FILE* f = fopen(HOST_FILE, "rb");
    if (!f) return "127.0.0.1";
    char b[128] = {};
    size_t n = fread(b, 1, sizeof(b) - 1, f);
    fclose(f);
    while (n && (b[n - 1] == '\n' || b[n - 1] == '\r' || b[n - 1] == ' ')) b[--n] = 0;
    size_t start = 0;
    while (b[start] == ' ') start++;
    return b[start] ? std::string(b + start) : std::string("127.0.0.1");
}

bool saveHost(const std::string& value, std::string& error) {
    if (value.empty() || value.size() > 100) { error = "Enter the PS4's local IP address."; return false; }
    for (unsigned char c : value) {
        if (!(isalnum(c) || c == '.' || c == '-' || c == ':')) {
            error = "Use only an IP address or local hostname."; return false;
        }
    }
    mkdir("/data/AS5", 0777);
    mkdir("/data/AS5/ftp", 0777);
    FILE* f = fopen(HOST_FILE, "wb");
    if (!f) { error = "Could not save the FTP host in /data/AS5/ftp."; return false; }
    bool ok = fwrite(value.data(), 1, value.size(), f) == value.size();
    ok = fclose(f) == 0 && ok;
    if (!ok) { error = "Could not write the FTP host setting."; return false; }
    error.clear();
    return true;
}

static int connectHost(const char* hostName, int port) {
    char service[16];
    snprintf(service, sizeof(service), "%d", port);
    struct addrinfo hints, *list = nullptr;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(hostName, service, &hints, &list) != 0 || !list) return -1;
    int fd = socket(list->ai_family, list->ai_socktype, list->ai_protocol);
    if (fd >= 0) {
        struct timeval tv; tv.tv_sec = 5; tv.tv_usec = 0;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(fd, list->ai_addr, list->ai_addrlen) != 0) { close(fd); fd = -1; }
    }
    freeaddrinfo(list);
    return fd;
}

static bool readLine(int fd, std::string& line) {
    line.clear();
    char c;
    while (line.size() < 2048) {
        ssize_t n = recv(fd, &c, 1, 0);
        if (n != 1) return false;
        if (c == '\n') return true;
        if (c != '\r') line += c;
    }
    return false;
}

static int response(int fd, std::string& first) {
    if (!readLine(fd, first) || first.size() < 3) return -1;
    int code = atoi(first.substr(0, 3).c_str());
    if (first.size() > 3 && first[3] == '-') {
        std::string line;
        std::string end = first.substr(0, 3) + " ";
        for (int i = 0; i < 80; i++) {
            if (!readLine(fd, line)) return -1;
            if (line.compare(0, end.size(), end) == 0) break;
        }
    }
    return code;
}

static int command(int fd, const char* cmd, std::string& line) {
    size_t n = strlen(cmd);
    if (send(fd, cmd, n, 0) != (ssize_t)n || send(fd, "\r\n", 2, 0) != 2) return -1;
    return response(fd, line);
}

static bool pasvEndpoint(const std::string& line, std::string& ip, int& port) {
    size_t a = line.find('('), b = line.find(')', a == std::string::npos ? 0 : a + 1);
    if (a == std::string::npos || b == std::string::npos) return false;
    int h1, h2, h3, h4, p1, p2;
    if (sscanf(line.substr(a + 1, b - a - 1).c_str(), "%d,%d,%d,%d,%d,%d",
               &h1, &h2, &h3, &h4, &p1, &p2) != 6) return false;
    if (h1 < 0 || h1 > 255 || h2 < 0 || h2 > 255 || h3 < 0 || h3 > 255 ||
        h4 < 0 || h4 > 255 || p1 < 0 || p1 > 255 || p2 < 0 || p2 > 255) return false;
    char buf[32]; snprintf(buf, sizeof(buf), "%d.%d.%d.%d", h1, h2, h3, h4);
    ip = buf; port = p1 * 256 + p2;
    return port > 0;
}

// Open an FTP passive data connection. Some GoldHEN builds advertise
// 0.0.0.0 or an unreachable interface in the 227 response; in that case,
// retry the same passive port against the configured control host.
static int passiveDataSocket(int ctl, const std::string& controlHost, std::string& detail) {
    std::string line, dataIp;
    int port = 0;
    int code = command(ctl, "PASV", line);
    if (code == 227 && pasvEndpoint(line, dataIp, port)) {
        int fd = connectHost(dataIp.c_str(), port);
        if (fd >= 0) return fd;
        if (dataIp != controlHost) {
            fd = connectHost(controlHost.c_str(), port);
            if (fd >= 0) return fd;
        }
    }

    // EPSV carries only a port and always uses the control connection's host.
    code = command(ctl, "EPSV", line);
    if (code == 229) {
        size_t a = line.find('('), b = line.find(')', a == std::string::npos ? 0 : a + 1);
        if (a != std::string::npos && b != std::string::npos) {
            std::string tuple = line.substr(a + 1, b - a - 1);
            size_t last = tuple.find_last_of('|');
            if (last != std::string::npos) {
                size_t prev = tuple.find_last_of('|', last > 0 ? last - 1 : 0);
                if (prev != std::string::npos) {
                    int p = atoi(tuple.substr(prev + 1, last - prev - 1).c_str());
                    if (p > 0 && p <= 65535) {
                        int fd = connectHost(controlHost.c_str(), p);
                        if (fd >= 0) return fd;
                    }
                }
            }
        }
    }
    detail = "Could not open an FTP passive data connection (PASV/EPSV).";
    return -1;
}

bool downloadAppDb(std::string& detail) {
    std::string h = host();
    int ctl = connectHost(h.c_str(), FTP_PORT);
    if (ctl < 0) { detail = "FTP connection failed at " + h + ":2121. Check the PS4 IP and that GoldHEN FTP is running."; return false; }
    std::string line;
    int code = response(ctl, line);
    if (code != 220) { close(ctl); detail = "FTP server did not send a ready response."; return false; }
    code = command(ctl, "USER anonymous", line);
    if (code == 331) {
        // GoldHEN accepts anonymous FTP without credentials. Try a blank
        // password first, matching clients configured with empty login fields.
        code = command(ctl, "PASS", line);
        // Some FTP clients supply the conventional anonymous email string.
        if (code != 230) {
            code = command(ctl, "USER anonymous", line);
            if (code == 331) code = command(ctl, "PASS anonymous@", line);
        }
    }
    if (code != 230) { close(ctl); detail = "FTP anonymous login was rejected (blank and standard anonymous login tried)."; return false; }
    if (command(ctl, "TYPE I", line) != 200) { close(ctl); detail = "FTP server refused binary transfer mode."; return false; }
    int data = passiveDataSocket(ctl, h, detail);
    if (data < 0) { close(ctl); return false; }
    code = command(ctl, "RETR /system_data/priv/mms/app.db", line);
    if (code != 125 && code != 150) {
        close(data); close(ctl); detail = "GoldHEN FTP could not read app.db (server response " + std::to_string(code) + ")."; return false;
    }
    mkdir("/data/AS5", 0777);
    mkdir("/data/AS5/ftp", 0777);
    FILE* out = fopen(TMP_FILE, "wb");
    if (!out) { close(data); close(ctl); detail = "AS5 could not create its local database copy."; return false; }
    size_t total = 0; bool ok = true; char buf[8192];
    for (;;) {
        ssize_t n = recv(data, buf, sizeof(buf), 0);
        if (n == 0) break;
        if (n < 0) { ok = false; break; }
        if (total + (size_t)n > MAX_DB || fwrite(buf, 1, (size_t)n, out) != (size_t)n) { ok = false; break; }
        total += (size_t)n;
    }
    close(data);
    bool fileOk = fclose(out) == 0;
    int doneCode = response(ctl, line);
    close(ctl);
    if (!ok || !fileOk || (doneCode != 226 && doneCode != 250) || total < 100 ||
        rename(TMP_FILE, DB_FILE) != 0) {
        unlink(TMP_FILE);
        detail = "FTP database download was incomplete or invalid (bytes " + std::to_string(total) + ", reply " +
                 std::to_string(doneCode) + "). The previous local copy was kept.";
        return false;
    }
    FILE* check = fopen(DB_FILE, "rb");
    char header[16] = {};
    size_t got = check ? fread(header, 1, sizeof(header), check) : 0;
    if (check) fclose(check);
    if (got != 16 || memcmp(header, "SQLite format 3", 16) != 0) {
        detail = "FTP returned a file that is not a SQLite database.";
        return false;
    }
    detail = "Read-only FTP import succeeded: " + std::to_string(total) + " bytes from " + h + ":2121.";
    return true;
}

// Read-only NLST of /user/app. The only local write is AS5's own JSON file.
// This is deliberately separate from startup scanning; call it only when the
// user selects the explicit Settings action.
bool exportUserAppsJson(std::string& detail) {
    const std::string h = host();
    int ctl = connectHost(h.c_str(), FTP_PORT);
    if (ctl < 0) { detail = "FTP connection failed at " + h + ":2121."; return false; }
    std::string line;
    int code = response(ctl, line);
    if (code != 220) { close(ctl); detail = "FTP server did not send a ready response."; return false; }
    // Match the known-working GoldHEN login sequence used by downloadAppDb:
    // USER anonymous, blank PASS, then retry with the conventional anonymous@.
    code = command(ctl, "USER anonymous", line);
    int lastCode = code;
    std::string lastReply = line;
    bool sessionReady = false;
    if (code == 331) {
        code = command(ctl, "PASS", line);
        lastCode = code; lastReply = line;
        sessionReady = (code == 230);
    } else {
        sessionReady = (code == 230);
    }
    if (!sessionReady) {
        code = command(ctl, "USER anonymous", line);
        lastCode = code; lastReply = line;
        if (code == 331) {
            code = command(ctl, "PASS anonymous@", line);
            lastCode = code; lastReply = line;
            sessionReady = (code == 230);
        } else {
            sessionReady = (code == 230);
        }
    }
    if (sessionReady) {
        code = command(ctl, "TYPE A", line);
        lastCode = code; lastReply = line;
        sessionReady = (code == 200);
    }
    if (!sessionReady) {
        close(ctl);
        detail = "FTP login failed (reply " + std::to_string(lastCode) + "): " + lastReply;
        return false;
    }
    int data = passiveDataSocket(ctl, h, detail);
    if (data < 0) { close(ctl); return false; }
    code = command(ctl, "NLST /user/app", line);
    if (code != 125 && code != 150) {
        close(data); close(ctl);
        detail = "GoldHEN FTP could not list /user/app (server response " + std::to_string(code) + ").";
        return false;
    }
    std::string listing;
    char buf[4096];
    bool ok = true;
    for (;;) {
        ssize_t n = recv(data, buf, sizeof(buf), 0);
        if (n == 0) break;
        if (n < 0) { ok = false; break; }
        if (listing.size() + (size_t)n > 1024u * 1024u) { ok = false; break; }
        listing.append(buf, (size_t)n);
    }
    close(data);
    int doneCode = response(ctl, line);
    close(ctl);
    if (!ok || (doneCode != 226 && doneCode != 250)) {
        detail = "FTP folder listing was incomplete (server reply " + std::to_string(doneCode) + ").";
        return false;
    }

    std::vector<std::string> ids;
    size_t at = 0;
    while (at < listing.size()) {
        size_t end = listing.find('\n', at);
        if (end == std::string::npos) end = listing.size();
        std::string entry = listing.substr(at, end - at);
        at = end + 1;
        while (!entry.empty() && (entry.back() == '\r' || entry.back() == ' ' || entry.back() == '\t')) entry.pop_back();
        size_t slash = entry.find_last_of('/');
        if (slash != std::string::npos) entry = entry.substr(slash + 1);
        if (entry.size() != 9) continue;
        bool valid = true;
        for (int i = 0; i < 4; ++i) if (entry[i] < 'A' || entry[i] > 'Z') valid = false;
        for (int i = 4; i < 9; ++i) if (entry[i] < '0' || entry[i] > '9') valid = false;
        if (!valid) continue;
        bool duplicate = false;
        for (const auto& id : ids) if (id == entry) { duplicate = true; break; }
        if (!duplicate) ids.push_back(entry);
        if (ids.size() > 2000) { detail = "The folder listing contained too many title IDs; no JSON was written."; return false; }
    }
    if (ids.empty()) {
        detail = "FTP listed /user/app, but no valid title-ID folders were found. The existing JSON was left untouched.";
        return false;
    }

    mkdir("/data/AS5", 0777);
    mkdir("/data/AS5/library", 0777);
    const char* tmpPath = "/data/AS5/library/games.json.tmp";
    const char* outPath = "/data/AS5/library/games.json";
    FILE* out = fopen(tmpPath, "wb");
    if (!out) { detail = "Could not create the JSON file in AS5 storage."; return false; }
    bool wrote = fprintf(out, "{\"format\":\"as5-games-v1\",\"source\":\"GoldHEN FTP /user/app\",\"games\":[") > 0;
    for (size_t i = 0; wrote && i < ids.size(); ++i) {
        if (i) wrote = fprintf(out, ",") > 0;
        if (wrote) wrote = fprintf(out, "{\"title_id\":\"%s\",\"installed\":true}", ids[i].c_str()) > 0;
    }
    if (wrote) wrote = fprintf(out, "]}\n") > 0;
    bool closed = fclose(out) == 0;
    if (!wrote || !closed || rename(tmpPath, outPath) != 0) {
        unlink(tmpPath);
        detail = "Could not finish saving games.json; the previous JSON was kept.";
        return false;
    }
    detail = "Created /data/AS5/library/games.json with " + std::to_string(ids.size()) +
             " installed title ID(s) from /user/app. First IDs: ";
    for (size_t i = 0; i < ids.size() && i < 8; ++i) {
        if (i) detail += ", ";
        detail += ids[i];
    }
    detail += ". AS5 will match these IDs against app.db.";
    return true;
}


static std::mutex s_exportMutex;
static bool s_exportBusy = false;
static bool s_exportReady = false;
static bool s_exportOk = false;
static std::string s_exportDetail;

static void exportDebug(const char* stage) {
    mkdir("/data/AS5", 0777);
    mkdir("/data/AS5/ftp", 0777);
    FILE* f = fopen("/data/AS5/ftp/scan-debug.log", "ab");
    if (!f) return;
    fprintf(f, "%s\\n", stage);
    fclose(f);
}

static void* exportWorker(void*) {
    exportDebug("worker: entered");
    std::string detail;
    bool ok = exportUserAppsJson(detail);
    exportDebug(ok ? "worker: FTP export succeeded" : "worker: FTP export returned an error");
    {
        std::lock_guard<std::mutex> lock(s_exportMutex);
        s_exportOk = ok;
        s_exportDetail = detail;
        s_exportReady = true;
        s_exportBusy = false;
    }
    exportDebug("worker: result published");
    return nullptr;
}

bool startExportUserAppsJson(std::string& error) {
    exportDebug("start: entered");
    std::lock_guard<std::mutex> lock(s_exportMutex);
    if (s_exportBusy) { error = "The FTP game export is already running."; return false; }
    s_exportBusy = true;
    s_exportReady = false;
    s_exportDetail.clear();
    exportDebug("start: state reset");
    OrbisPthreadAttr attr;
    int r = scePthreadAttrInit(&attr);
    if (r < 0) {
        s_exportBusy = false;
        exportDebug("start: pthread attr init failed");
        error = "AS5 could not initialize the FTP worker.";
        return false;
    }
    exportDebug("start: pthread attr initialized");
    r = scePthreadAttrSetstacksize(&attr, 1024 * 1024);
    if (r < 0) {
        scePthreadAttrDestroy(&attr);
        s_exportBusy = false;
        exportDebug("start: pthread stack setup failed");
        error = "AS5 could not configure the FTP worker stack.";
        return false;
    }
    exportDebug("start: pthread stack configured");
    OrbisPthread thread;
    r = scePthreadCreate(&thread, &attr, exportWorker, nullptr, "AS5FtpExport");
    exportDebug(r < 0 ? "start: pthread create failed" : "start: pthread created");
    scePthreadAttrDestroy(&attr);
    if (r < 0) {
        s_exportBusy = false;
        error = "AS5 could not start the FTP worker.";
        return false;
    }
    r = scePthreadDetach(thread);
    exportDebug(r < 0 ? "start: pthread detach failed" : "start: pthread detached");
    error.clear();
    return true;
}

bool exportBusy() {
    std::lock_guard<std::mutex> lock(s_exportMutex);
    return s_exportBusy;
}

bool takeExportResult(bool& ok, std::string& detail) {
    std::lock_guard<std::mutex> lock(s_exportMutex);
    if (!s_exportReady) return false;
    ok = s_exportOk;
    detail = s_exportDetail;
    s_exportReady = false;
    return true;
}

}
