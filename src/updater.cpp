// AS5 in-app updater. Uses the OpenOrbis SceNet/SceSsl/SceHttp APIs.
// TLS certificate verification is left enabled; AS5 never installs a custom
// "accept every certificate" callback.
#include "updater.h"
#include <orbis/Http.h>
#include <orbis/Ssl.h>
#include <orbis/Net.h>
#include <orbis/Sysmodule.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <functional>
#include <string>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <unistd.h>

namespace as5 {
namespace updater {

static const char* RELEASE_API =
    "https://api.github.com/repos/kkaixzz/as5-launcher/releases/tags/as5-rebuild-latest";
static const char* PACKAGE_PATH = "/data/AS5/updates/AS5.pkg";
static const char* PART_PATH = "/data/AS5/updates/AS5.pkg.part";
static const char* CURRENT_VERSION = "2.1.2-dev";

static std::mutex g_mutex;
static std::atomic<bool> g_busy(false);
static std::string g_downloadUrl;
static Status g_status = { IDLE, "", "Not checked yet", "", 0, 0, false };

static void setState(State s, const std::string& message) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status.state = s;
    g_status.message = message;
}
static void setRelease(const std::string& version, const std::string& url) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_downloadUrl = url;
    g_status.version = version;
    g_status.message = "Update available: " + version;
    g_status.state = AVAILABLE;
    g_status.hasPackage = false;
}
static void setProgress(uint64_t got, uint64_t total) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status.received = got;
    g_status.total = total;
}
Status getStatus() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status;
}

static bool netInit(int& pool, int& ssl, int& http) {
    pool = ssl = http = -1;
    // Load each dependency once. Re-loading internal modules and tearing down
    // the shared network stack from a detached worker can destabilize the app.
    static std::once_flag modulesOnce;
    static int moduleResult = 0;
    std::call_once(modulesOnce, [] {
        int n = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET);
        int s = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL);
        int h = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP);
        if (n < 0 || s < 0 || h < 0) moduleResult = (n < 0 ? n : (s < 0 ? s : h));
    });
    if (moduleResult < 0) {
        printf("[AS5 updater] sysmodule load failed: 0x%08X\\n", (unsigned)moduleResult);
        return false;
    }
    static std::once_flag netOnce;
    static int netResult = 0;
    std::call_once(netOnce, [] { netResult = sceNetInit(); });
    if (netResult < 0) {
        printf("[AS5 updater] sceNetInit failed: 0x%08X\\n", (unsigned)netResult);
        return false;
    }
    // SSL is process-wide for this app. Initialize it once instead of leaking
    // a new SSL context on every check/download.
    static std::once_flag sslOnce;
    static int sharedSsl = -1;
    std::call_once(sslOnce, [] { sharedSsl = sceSslInit(SSL_POOLSIZE); });
    if (sharedSsl < 0) {
        printf("[AS5 updater] sceSslInit failed: 0x%08X\\n", (unsigned)sharedSsl);
        return false;
    }
    ssl = sharedSsl;
    pool = sceNetPoolCreate("AS5Updater", 4 * 1024, 0);
    if (pool < 0) {
        printf("[AS5 updater] sceNetPoolCreate failed: 0x%08X\\n", (unsigned)pool);
        return false;
    }
    http = sceHttpInit(pool, ssl, LIBHTTP_POOLSIZE);
    if (http < 0) printf("[AS5 updater] sceHttpInit: 0x%08X\\n", (unsigned)http);
    return http >= 0;
}
static void netEnd(int pool, int ssl, int http) {
    // The PS4 app shares the process network stack with other system services.
    // Tear down only request-scoped HTTP/pool resources; do not terminate the
    // global SSL or network modules from this detached worker.
    if (http >= 0) sceHttpTerm(http);
    // SSL and the network module are shared, process-lifetime resources.
    (void)ssl;
    if (pool >= 0) sceNetPoolDestroy(pool);
}

static std::string headerLocation(int req) {
    char* raw = NULL;
    size_t n = 0;
    if (sceHttpGetAllResponseHeaders(req, &raw, &n) < 0 || !raw || !n) return "";
    std::string h(raw, n);
    size_t p = 0;
    while (p < h.size()) {
        size_t e = h.find('\n', p);
        if (e == std::string::npos) e = h.size();
        std::string line = h.substr(p, e - p);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        std::string low = line;
        for (size_t i = 0; i < low.size(); ++i) low[i] = (char)tolower((unsigned char)low[i]);
        if (low.compare(0, 9, "location:") == 0) {
            size_t q = line.find(':');
            std::string value = q == std::string::npos ? "" : line.substr(q + 1);
            size_t first = value.find_first_not_of(" \t");
            return first == std::string::npos ? "" : value.substr(first);
        }
        p = e + 1;
    }
    return "";
}

static bool httpGet(const std::string& initialUrl,
                    const std::function<bool(const void*, size_t)>& sink,
                    uint64_t& contentLength,
                    std::string& error) {
    int pool, ssl, http;
    if (!netInit(pool, ssl, http)) {
        netEnd(pool, ssl, http);
        error = "Could not initialize PS4 network services";
        return false;
    }

    std::string url = initialUrl;
    bool ok = false;
    for (int redirect = 0; redirect <= 5; ++redirect) {
        int tpl = sceHttpCreateTemplate(http, "AS5-Updater/2.1", ORBIS_HTTP_VERSION_1_1, 1);
        int conn = -1, req = -1, code = 0;
        if (tpl < 0) { error = "HTTPS template failed"; break; }
        conn = sceHttpCreateConnectionWithURL(tpl, url.c_str(), 1);
        if (conn < 0) { error = "HTTPS connection failed"; sceHttpDeleteTemplate(tpl); break; }
        req = sceHttpCreateRequestWithURL(conn, ORBIS_METHOD_GET, url.c_str(), 0);
        if (req < 0) {
            error = "HTTPS request failed";
            sceHttpDeleteConnection(conn); sceHttpDeleteTemplate(tpl); break;
        }
        sceHttpAddRequestHeader(req, "Accept", "application/vnd.github+json", 0);
        int r = sceHttpSendRequest(req, NULL, 0);
        if (r < 0 || sceHttpGetStatusCode(req, &code) < 0) {
            error = "Could not read the HTTPS response";
        } else if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
            std::string next = headerLocation(req);
            if (next.empty()) error = "GitHub redirect did not include a destination";
            else url = next;
        } else if (code != 200) {
            char b[80]; snprintf(b, sizeof(b), "GitHub returned HTTP %d", code); error = b;
        } else {
            int lenType = ORBIS_HTTP_CONTENTLEN_NOT_FOUND;
            size_t length = 0;
            if (sceHttpGetResponseContentLength(req, &lenType, &length) == 0 &&
                lenType == ORBIS_HTTP_CONTENTLEN_EXIST) contentLength = (uint64_t)length;
            else contentLength = 0;

            unsigned char buffer[64 * 1024];
            uint64_t received = 0;
            for (;;) {
                int count = sceHttpReadData(req, buffer, sizeof(buffer));
                if (count < 0) { error = "Download stream failed"; break; }
                if (count == 0) { ok = true; break; }
                if (!sink(buffer, (size_t)count)) { error = "Could not save downloaded data"; break; }
                received += (uint64_t)count;
                setProgress(received, contentLength);
            }
        }
        if (req >= 0) sceHttpDeleteRequest(req);
        if (conn >= 0) sceHttpDeleteConnection(conn);
        if (tpl >= 0) sceHttpDeleteTemplate(tpl);
        if (ok || (code != 301 && code != 302 && code != 303 && code != 307 && code != 308)) break;
    }
    netEnd(pool, ssl, http);
    return ok;
}

static std::string jsonString(const std::string& json, const char* key) {
    std::string token = std::string("\"") + key + "\"";
    size_t p = json.find(token);
    if (p == std::string::npos) return "";
    p = json.find(':', p + token.size());
    if (p == std::string::npos) return "";
    p = json.find('"', p + 1);
    if (p == std::string::npos) return "";
    ++p;
    std::string out;
    bool escaped = false;
    for (; p < json.size(); ++p) {
        char c = json[p];
        if (escaped) {
            if (c == 'n') out += '\n';
            else if (c == 'r') out += '\r';
            else out += c;
            escaped = false;
        } else if (c == '\\') escaped = true;
        else if (c == '"') break;
        else out += c;
    }
    return out;
}

static void checkWorker() {
    setState(CHECKING, "Checking GitHub Releases...");
    std::string body, error;
    uint64_t len = 0;
    bool ok = httpGet(RELEASE_API, [&](const void* p, size_t n) {
        if (body.size() + n > 1024 * 1024) return false;
        body.append((const char*)p, n); return true;
    }, len, error);
    if (!ok) setState(FAILED, error.empty() ? "Could not check for updates" : error);
    else {
        std::string name = jsonString(body, "name");
        std::string url = jsonString(body, "browser_download_url");
        if (name.empty() || url.empty() || url.find(".pkg") == std::string::npos) {
            setState(FAILED, "No AS5 PKG asset was found in the development release");
        } else {
            const std::string prefix = "AS5 v";
            std::string version = name.compare(0, prefix.size(), prefix) == 0 ? name.substr(prefix.size()) : name;
            if (version == CURRENT_VERSION) {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_status.state = CURRENT;
                g_status.version = version;
                g_status.message = "You're up to date";
            } else setRelease(version, url);
        }
    }
    g_busy.store(false);
}

bool checkAsync() {
    bool expected = false;
    if (!g_busy.compare_exchange_strong(expected, true)) return false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.state = CHECKING; g_status.message = "Starting update check";
        g_status.received = g_status.total = 0;
    }
    try {
        std::thread([] {
            try { checkWorker(); }
            catch (...) {
                setState(FAILED, "Update check stopped after an internal error");
                g_busy.store(false);
                printf("[AS5 updater] update-check worker threw an exception\\n");
            }
        }).detach();
    } catch (...) {
        setState(FAILED, "Could not start the update-check worker");
        g_busy.store(false);
        return false;
    }
    return true;
}

static void downloadWorker(std::string url) {
    setState(DOWNLOADING, "Downloading update...");
    mkdir("/data/AS5", 0777);
    mkdir("/data/AS5/updates", 0777);
    FILE* f = fopen(PART_PATH, "wb");
    if (!f) {
        setState(FAILED, "Cannot create /data/AS5/updates");
        g_busy.store(false); return;
    }
    std::string error;
    uint64_t length = 0;
    bool ok = httpGet(url, [&](const void* p, size_t n) {
        return fwrite(p, 1, n, f) == n;
    }, length, error);
    bool closed = fclose(f) == 0;
    if (ok && closed) {
        struct stat st;
        if (stat(PART_PATH, &st) != 0 || st.st_size <= 4 ||
            (length && (uint64_t)st.st_size != length)) {
            ok = false; error = "Downloaded file size did not match the server response";
        } else {
            FILE* check = fopen(PART_PATH, "rb");
            unsigned char magic[4] = {0,0,0,0};
            size_t n = check ? fread(magic, 1, 4, check) : 0;
            if (check) fclose(check);
            if (n != 4 || magic[0] != 0x7f || magic[1] != 'C' || magic[2] != 'N' || magic[3] != 'T') {
                ok = false; error = "The downloaded file is not a valid PS4 PKG";
            }
        }
    }
    if (ok) {
        remove(PACKAGE_PATH);
        if (rename(PART_PATH, PACKAGE_PATH) != 0) { ok = false; error = "Could not finalize the PKG file"; }
    }
    if (!ok) {
        remove(PART_PATH);
        setState(FAILED, error.empty() ? "Update download failed" : error);
    } else {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.state = DOWNLOADED;
        g_status.message = "Update downloaded. Ready for installation handoff.";
        g_status.packagePath = PACKAGE_PATH;
        g_status.hasPackage = true;
    }
    g_busy.store(false);
}

bool downloadAsync() {
    bool expected = false;
    if (!g_busy.compare_exchange_strong(expected, true)) return false;
    std::string url;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_status.state != AVAILABLE || g_downloadUrl.empty()) { g_busy.store(false); return false; }
        url = g_downloadUrl;
        g_status.state = DOWNLOADING; g_status.message = "Starting download";
        g_status.received = g_status.total = 0;
    }
    try {
        std::thread([url] {
            try { downloadWorker(url); }
            catch (...) {
                setState(FAILED, "Download stopped after an internal error");
                g_busy.store(false);
                printf("[AS5 updater] download worker threw an exception\\n");
            }
        }).detach();
    } catch (...) {
        setState(FAILED, "Could not start the download worker");
        g_busy.store(false);
        return false;
    }
    return true;
}

} // namespace updater
} // namespace as5
