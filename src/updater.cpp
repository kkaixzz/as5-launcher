// AS5 in-app updater. System networking exports are resolved from their
// runtime modules because the OpenOrbis toolchain does not link these stubs.
#include "updater.h"
#include <orbis/libkernel.h>
#include <orbis/Http.h>
#include <orbis/Ssl.h>
#include <orbis/Net.h>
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
static const char* CURRENT_VERSION = "2.1.0-dev";

struct Api {
    int netModule, sslModule, httpModule;
    int pool, ssl, http;
    int32_t (*netInit)();
    int32_t (*netPoolCreate)(const char*, int32_t, int32_t);
    void (*netPoolDestroy)(int32_t);
    int32_t (*sslInit)(size_t);
    void (*sslTerm)(int32_t);
    int32_t (*httpInit)(int32_t, int32_t, size_t);
    int32_t (*httpTerm)(int32_t);
    int32_t (*httpCreateTemplate)(int32_t, const char*, int32_t, int32_t);
    int32_t (*httpCreateConnectionWithURL)(int32_t, const char*, bool);
    int32_t (*httpCreateRequestWithURL)(int32_t, int32_t, const char*, uint64_t);
    int32_t (*httpAddRequestHeader)(int32_t, const char*, const char*, int32_t);
    int32_t (*httpSendRequest)(int32_t, const void*, size_t);
    int32_t (*httpGetStatusCode)(int32_t, int32_t*);
    int32_t (*httpGetAllResponseHeaders)(int32_t, char**, size_t*);
    int32_t (*httpGetResponseContentLength)(int32_t, int32_t*, size_t*);
    int32_t (*httpReadData)(int32_t, void*, uint32_t);
    int32_t (*httpDeleteRequest)(int32_t);
    int32_t (*httpDeleteConnection)(int32_t);
    int32_t (*httpDeleteTemplate)(int32_t);
};
static Api g_api = {};
static std::mutex g_mutex;
static std::atomic<bool> g_busy(false);
static std::string g_downloadUrl;
static Status g_status = { IDLE, "", "Not checked yet", "", 0, 0, false };

template <typename T>
static bool resolve(int module, const char* name, T& fn) {
    void* address = NULL;
    if (module < 0 || sceKernelDlsym(module, name, &address) < 0 || !address) return false;
    fn = reinterpret_cast<T>(address);
    return true;
}

static bool netInit(std::string& error) {
    memset(&g_api, 0, sizeof(g_api));
    g_api.netModule = g_api.sslModule = g_api.httpModule = -1;
    g_api.pool = g_api.ssl = g_api.http = -1;
    g_api.netModule = (int)sceKernelLoadStartModule("/system/common/lib/libSceNet.sprx", 0, NULL, 0, NULL, NULL);
    g_api.sslModule = (int)sceKernelLoadStartModule("/system/common/lib/libSceSsl.sprx", 0, NULL, 0, NULL, NULL);
    g_api.httpModule = (int)sceKernelLoadStartModule("/system/common/lib/libSceHttp.sprx", 0, NULL, 0, NULL, NULL);
    if (g_api.netModule < 0 || g_api.sslModule < 0 || g_api.httpModule < 0) {
        error = "Could not load PS4 HTTPS modules";
        return false;
    }
#define AS5_RESOLVE(module, symbol, field) if (!resolve(module, symbol, g_api.field)) { error = std::string("Missing system API: ") + symbol; return false; }
    AS5_RESOLVE(g_api.netModule, "sceNetInit", netInit)
    AS5_RESOLVE(g_api.netModule, "sceNetPoolCreate", netPoolCreate)
    AS5_RESOLVE(g_api.netModule, "sceNetPoolDestroy", netPoolDestroy)
    AS5_RESOLVE(g_api.sslModule, "sceSslInit", sslInit)
    AS5_RESOLVE(g_api.sslModule, "sceSslTerm", sslTerm)
    AS5_RESOLVE(g_api.httpModule, "sceHttpInit", httpInit)
    AS5_RESOLVE(g_api.httpModule, "sceHttpTerm", httpTerm)
    AS5_RESOLVE(g_api.httpModule, "sceHttpCreateTemplate", httpCreateTemplate)
    AS5_RESOLVE(g_api.httpModule, "sceHttpCreateConnectionWithURL", httpCreateConnectionWithURL)
    AS5_RESOLVE(g_api.httpModule, "sceHttpCreateRequestWithURL", httpCreateRequestWithURL)
    AS5_RESOLVE(g_api.httpModule, "sceHttpAddRequestHeader", httpAddRequestHeader)
    AS5_RESOLVE(g_api.httpModule, "sceHttpSendRequest", httpSendRequest)
    AS5_RESOLVE(g_api.httpModule, "sceHttpGetStatusCode", httpGetStatusCode)
    AS5_RESOLVE(g_api.httpModule, "sceHttpGetAllResponseHeaders", httpGetAllResponseHeaders)
    AS5_RESOLVE(g_api.httpModule, "sceHttpGetResponseContentLength", httpGetResponseContentLength)
    AS5_RESOLVE(g_api.httpModule, "sceHttpReadData", httpReadData)
    AS5_RESOLVE(g_api.httpModule, "sceHttpDeleteRequest", httpDeleteRequest)
    AS5_RESOLVE(g_api.httpModule, "sceHttpDeleteConnection", httpDeleteConnection)
    AS5_RESOLVE(g_api.httpModule, "sceHttpDeleteTemplate", httpDeleteTemplate)
#undef AS5_RESOLVE

    if (g_api.netInit() < 0) { error = "sceNetInit failed"; return false; }
    g_api.pool = g_api.netPoolCreate("AS5Updater", 4 * 1024, 0);
    if (g_api.pool < 0) { error = "Could not create network pool"; return false; }
    g_api.ssl = g_api.sslInit(SSL_POOLSIZE);
    if (g_api.ssl < 0) { error = "Could not initialize SSL"; return false; }
    g_api.http = g_api.httpInit(g_api.pool, g_api.ssl, LIBHTTP_POOLSIZE);
    if (g_api.http < 0) { error = "Could not initialize HTTP"; return false; }
    return true;
}
static void netEnd() {
    if (g_api.http >= 0 && g_api.httpTerm) g_api.httpTerm(g_api.http);
    if (g_api.ssl >= 0 && g_api.sslTerm) g_api.sslTerm(g_api.ssl);
    if (g_api.pool >= 0 && g_api.netPoolDestroy) g_api.netPoolDestroy(g_api.pool);
}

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

static std::string headerLocation(int req) {
    char* raw = NULL;
    size_t n = 0;
    if (g_api.httpGetAllResponseHeaders(req, &raw, &n) < 0 || !raw || !n) return "";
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
    if (!netInit(error)) { netEnd(); return false; }
    std::string url = initialUrl;
    bool ok = false;
    for (int redirect = 0; redirect <= 5; ++redirect) {
        int tpl = g_api.httpCreateTemplate(g_api.http, "AS5-Updater/2.1", ORBIS_HTTP_VERSION_1_1, 1);
        int conn = -1, req = -1, code = 0;
        if (tpl < 0) { error = "HTTPS template failed"; break; }
        conn = g_api.httpCreateConnectionWithURL(tpl, url.c_str(), true);
        if (conn < 0) { error = "HTTPS connection failed"; g_api.httpDeleteTemplate(tpl); break; }
        req = g_api.httpCreateRequestWithURL(conn, ORBIS_METHOD_GET, url.c_str(), 0);
        if (req < 0) {
            error = "HTTPS request failed";
            g_api.httpDeleteConnection(conn); g_api.httpDeleteTemplate(tpl); break;
        }
        g_api.httpAddRequestHeader(req, "Accept", "application/vnd.github+json", 0);
        int r = g_api.httpSendRequest(req, NULL, 0);
        if (r < 0 || g_api.httpGetStatusCode(req, &code) < 0) {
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
            if (g_api.httpGetResponseContentLength(req, &lenType, &length) == 0 &&
                lenType == ORBIS_HTTP_CONTENTLEN_EXIST) contentLength = (uint64_t)length;
            else contentLength = 0;
            unsigned char buffer[64 * 1024];
            uint64_t received = 0;
            for (;;) {
                int count = g_api.httpReadData(req, buffer, sizeof(buffer));
                if (count < 0) { error = "Download stream failed"; break; }
                if (count == 0) { ok = true; break; }
                if (!sink(buffer, (size_t)count)) { error = "Could not save downloaded data"; break; }
                received += (uint64_t)count;
                setProgress(received, contentLength);
            }
        }
        if (req >= 0) g_api.httpDeleteRequest(req);
        if (conn >= 0) g_api.httpDeleteConnection(conn);
        if (tpl >= 0) g_api.httpDeleteTemplate(tpl);
        if (ok || (code != 301 && code != 302 && code != 303 && code != 307 && code != 308)) break;
    }
    netEnd();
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
    std::thread(checkWorker).detach();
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
    std::thread(downloadWorker, url).detach();
    return true;
}

} // namespace updater
} // namespace as5
