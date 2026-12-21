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

bool downloadAppDb(std::string& detail) {
    std::string h = host();
    int ctl = connectHost(h.c_str(), FTP_PORT);
    if (ctl < 0) { detail = "FTP connection failed at " + h + ":2121. Check the PS4 IP and that GoldHEN FTP is running."; return false; }
    std::string line;
    int code = response(ctl, line);
    if (code != 220) { close(ctl); detail = "FTP server did not send a ready response."; return false; }
    // GoldHEN clients commonly leave BOTH username and password empty.
    // Send an empty USER argument first, then try anonymous variants as fallbacks.
    code = command(ctl, "USER ", line);
    std::string blankReply = line;
    int blankCode = code;
    if (code == 331) {
        code = command(ctl, "PASS", line);
        blankReply = line;
        blankCode = code;
    }
    if (code != 230) {
        int anonCode = command(ctl, "USER anonymous", line);
        std::string anonReply = line;
        if (anonCode == 331) {
            anonCode = command(ctl, "PASS", line);
            anonReply = line;
        }
        if (anonCode != 230) {
            anonCode = command(ctl, "USER anonymous", line);
            if (anonCode == 331) anonCode = command(ctl, "PASS anonymous@", line);
            anonReply = line;
        }
        code = anonCode;
        if (code != 230) {
            close(ctl);
            detail = "FTP login rejected. Blank login reply: " + std::to_string(blankCode) +
                     " " + blankReply + "; anonymous fallback reply: " +
                     std::to_string(code) + " " + anonReply;
            return false;
        }
    }
    if (command(ctl, "TYPE I", line) != 200) { close(ctl); detail = "FTP server refused binary transfer mode."; return false; }
    code = command(ctl, "PASV", line);
    std::string dataIp; int dataPort = 0;
    if (code != 227 || !pasvEndpoint(line, dataIp, dataPort)) {
        close(ctl); detail = "FTP passive data connection was not available."; return false;
    }
    int data = connectHost(dataIp.c_str(), dataPort);
    if (data < 0) { close(ctl); detail = "Could not open the FTP passive data connection."; return false; }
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
}
