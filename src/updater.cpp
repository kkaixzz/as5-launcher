// AS5 in-app updater. Uses the OpenOrbis SceNet/SceSsl/SceHttp APIs.
// TLS certificate verification is left enabled; AS5 never installs a custom
// "accept every certificate" callback.
//
// Crash fix: the workers used to run on std::thread, which gets the PS4 default
// thread stack of 64 KiB, and httpGet() put a 64 KiB read buffer on that stack.
// Pressing "Check for updates" overflowed the worker's stack and took AS5 down.
// Workers now run on a kernel thread with an explicit 256 KiB stack, and the
// read buffer lives on the heap.
#include "updater.h"
#include "version.h"
#include <orbis/libkernel.h>
#include <orbis/Http.h>
#include <orbis/Ssl.h>
#include <orbis/Net.h>
#include <orbis/Sysmodule.h>
#include <atomic>
#include <mutex>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <unistd.h>

namespace as5 {
namespace updater {

// as5-rebuild publishes every CI build to the pre-release tagged as5-rebuild-latest.
// /releases/latest ignores pre-releases, so it would answer 404 for this repo.
static const char* RELEASE_API =
    "https://api.github.com/repos/kkaixzz/as5-launcher/releases/tags/as5-rebuild-latest";
static const char* PACKAGE_PATH = "/data/AS5/updates/AS5.pkg";
static const char* PART_PATH = "/data/AS5/updates/AS5.pkg.part";
static const char* CURRENT_VERSION = AS5_VERSION_STRING;              // from the Makefile
static const char* USER_AGENT = "AS5-Updater/" AS5_VERSION_STRING;   // GitHub's API requires one
static const size_t WORKER_STACK = 256 * 1024;
static const size_t READ_CHUNK = 16 * 1024;
static const size_t MAX_RELEASE_JSON = 1024 * 1024;
static const uint32_t CONNECT_TIMEOUT_US = 15u * 1000u * 1000u;
static const uint32_t RESOLVE_TIMEOUT_US = 10u * 1000u * 1000u;
static const uint32_t SEND_TIMEOUT_US = 15u * 1000u * 1000u;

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

static std::string codeText(const char* what, int code) {
    char b[192];
    snprintf(b, sizeof(b), "%s (0x%08X)", what, (unsigned)code);
    return b;
}

// ------------------------------------------------------------------ network
// Modules, libnet, SSL, the net pool and the HTTP context are set up once and
// kept for the life of the process. Only templates, connections and requests
// are created per transfer. A failed step is retried on the next check.
static std::mutex g_netMutex;
static bool g_modulesLoaded = false, g_netReady = false;
static int g_ssl = -1, g_pool = -1, g_http = -1;

static bool netInit(int& http, std::string& error) {
    std::lock_guard<std::mutex> lock(g_netMutex);
    if (g_http >= 0) { http = g_http; return true; }
    if (!g_modulesLoaded) {
        int n = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET);
        int s = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL);
        int h = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP);
        int bad = n < 0 ? n : (s < 0 ? s : (h < 0 ? h : 0));
        if (bad < 0) {
            error = codeText("The console's network modules could not be loaded", bad);
            printf("[AS5 updater] %s\n", error.c_str());
            return false;
        }
        g_modulesLoaded = true;
    }
    if (!g_netReady) {
        int r = sceNetInit();
        if (r < 0) {
            error = codeText("Network start-up failed", r);
            printf("[AS5 updater] sceNetInit: 0x%08X\n", (unsigned)r);
            return false;
        }
        g_netReady = true;
    }
    if (g_ssl < 0) {
        int r = sceSslInit(SSL_POOLSIZE);
        if (r < 0) {
            error = codeText("Secure connection start-up failed", r);
            printf("[AS5 updater] sceSslInit: 0x%08X\n", (unsigned)r);
            return false;
        }
        g_ssl = r;
    }
    if (g_pool < 0) {
        int r = sceNetPoolCreate("AS5Updater", 16 * 1024, 0);
        if (r < 0) {
            error = codeText("Network memory could not be reserved", r);
            printf("[AS5 updater] sceNetPoolCreate: 0x%08X\n", (unsigned)r);
            return false;
        }
        g_pool = r;
    }
    int r = sceHttpInit(g_pool, g_ssl, LIBHTTP_POOLSIZE);
    if (r < 0) {
        error = codeText("HTTP start-up failed", r);
        printf("[AS5 updater] sceHttpInit: 0x%08X\n", (unsigned)r);
        return false;
    }
    g_http = r;
    http = g_http;
    return true;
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

static bool isRedirect(int code) {
    return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
}

static std::string httpError(int code, bool releaseQuery) {
    char b[192];
    if (code == 403 || code == 429)
        snprintf(b, sizeof(b), "GitHub refused the request (HTTP %d), usually its hourly limit. Try again later.", code);
    else if (code == 404 && releaseQuery)
        snprintf(b, sizeof(b), "No AS5 development release is published on GitHub (HTTP 404)");
    else if (code == 404)
        snprintf(b, sizeof(b), "The update file is no longer on GitHub (HTTP 404). Check for updates again.");
    else if (code >= 500)
        snprintf(b, sizeof(b), "GitHub is having problems (HTTP %d). Try again later.", code);
    else
        snprintf(b, sizeof(b), "GitHub returned HTTP %d", code);
    return b;
}

// GET `initialUrl` and stream the body into `sink`. Every SCE handle created
// here is released before returning, on success and on every error path.
static bool httpGet(const std::string& initialUrl, const char* accept,
                    const std::function<bool(const void*, size_t)>& sink,
                    uint64_t& contentLength, int& httpCode, std::string& error, bool releaseQuery) {
    contentLength = 0;
    httpCode = 0;
    int http = -1;
    if (!netInit(http, error)) return false;

    std::vector<unsigned char> buffer(READ_CHUNK);   // heap, never the worker's stack
    std::string url = initialUrl;
    bool ok = false;
    for (int hop = 0; hop <= 5; ++hop) {
        bool follow = false;
        int tpl = sceHttpCreateTemplate(http, USER_AGENT, ORBIS_HTTP_VERSION_1_1, 1);
        if (tpl < 0) { error = codeText("Could not prepare the HTTPS request", tpl); break; }
        sceHttpSetConnectTimeOut(tpl, CONNECT_TIMEOUT_US);
        sceHttpSetResolveTimeOut(tpl, RESOLVE_TIMEOUT_US);
        sceHttpSetSendTimeOut(tpl, SEND_TIMEOUT_US);
        int conn = sceHttpCreateConnectionWithURL(tpl, url.c_str(), true);
        if (conn < 0) {
            error = codeText("Could not open an HTTPS connection", conn);
            sceHttpDeleteTemplate(tpl);
            break;
        }
        int req = sceHttpCreateRequestWithURL(conn, ORBIS_METHOD_GET, url.c_str(), 0);
        if (req < 0) {
            error = codeText("Could not create the HTTPS request", req);
            sceHttpDeleteConnection(conn);
            sceHttpDeleteTemplate(tpl);
            break;
        }
        if (accept) sceHttpAddRequestHeader(req, "Accept", accept, 0);
        int code = 0;
        int r = sceHttpSendRequest(req, NULL, 0);
        if (r < 0) {
            error = codeText("Couldn't reach GitHub. Check the console's internet connection", r);
        } else if ((r = sceHttpGetStatusCode(req, &code)) < 0) {
            error = codeText("GitHub sent no valid response", r);
        } else {
            httpCode = code;
            if (isRedirect(code)) {
                std::string next = headerLocation(req);
                if (next.compare(0, 8, "https://") != 0) error = "GitHub redirect did not include a valid destination";
                else { url = next; follow = true; }
            } else if (code != 200) {
                error = httpError(code, releaseQuery);
            } else {
                int lenType = ORBIS_HTTP_CONTENTLEN_NOT_FOUND;
                size_t length = 0;
                if (sceHttpGetResponseContentLength(req, &lenType, &length) == 0 && lenType == ORBIS_HTTP_CONTENTLEN_EXIST)
                    contentLength = (uint64_t)length;
                uint64_t received = 0;
                for (;;) {
                    int count = sceHttpReadData(req, buffer.data(), (uint32_t)buffer.size());
                    if (count < 0) { error = codeText("The connection to GitHub was interrupted", count); break; }
                    if (count == 0) {
                        if (contentLength && received != contentLength) error = "The response from GitHub was incomplete";
                        else ok = true;
                        break;
                    }
                    if (!sink(buffer.data(), (size_t)count)) { error = "Could not save downloaded data"; break; }
                    received += (uint64_t)count;
                    setProgress(received, contentLength);
                }
            }
        }
        sceHttpDeleteRequest(req);
        sceHttpDeleteConnection(conn);
        sceHttpDeleteTemplate(tpl);
        if (!follow) break;
        if (hop == 5) error = "GitHub redirected too many times";
    }
    return ok;
}

// ------------------------------------------------------------------ JSON
static size_t skipWs(const std::string& s, size_t i) {
    while (i < s.size() && isspace((unsigned char)s[i])) i++;
    return i;
}

// Reads the JSON string that starts at s[i] == '"'. On success `end` is the
// index just past the closing quote. Non-ASCII \uXXXX escapes become '?'.
static bool readJsonString(const std::string& s, size_t i, std::string& out, size_t& end) {
    out.clear();
    if (i >= s.size() || s[i] != '"') return false;
    for (++i; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"') { end = i + 1; return true; }
        if (c != '\\') { out += c; continue; }
        if (++i >= s.size()) return false;
        char e = s[i];
        switch (e) {
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'b': case 'f': break;
        case 'u': {
            if (i + 4 >= s.size()) return false;
            unsigned v = 0;
            for (int k = 1; k <= 4; k++) {
                char h = s[i + k];
                v <<= 4;
                if (h >= '0' && h <= '9') v |= (unsigned)(h - '0');
                else if (h >= 'a' && h <= 'f') v |= (unsigned)(h - 'a' + 10);
                else if (h >= 'A' && h <= 'F') v |= (unsigned)(h - 'A' + 10);
                else return false;
            }
            out += v < 0x80 ? (char)v : '?';
            i += 4;
            break;
        }
        default: out += e; break;
        }
    }
    return false;   // unterminated string: the response was cut off
}

struct ReleaseInfo {
    std::string name, tag, message;
    std::vector<std::string> urls;   // every assets[].browser_download_url
};

// Walks the whole document, so a truncated or malformed body is rejected
// instead of being half read.
static bool parseRelease(const std::string& j, ReleaseInfo& info) {
    size_t i = skipWs(j, 0);
    if (i >= j.size() || j[i] != '{') return false;
    int depth = 0;
    bool haveKey = false, closed = false;
    std::string key, str;
    while (i < j.size()) {
        char c = j[i];
        if (c == '"') {
            size_t end = 0;
            if (!readJsonString(j, i, str, end)) return false;
            size_t k = skipWs(j, end);
            if (!haveKey && k < j.size() && j[k] == ':') { key = str; haveKey = true; i = k + 1; continue; }
            if (haveKey) {
                if (depth == 1) {
                    if (key == "name") info.name = str;
                    else if (key == "tag_name") info.tag = str;
                    else if (key == "message") info.message = str;
                }
                if (key == "browser_download_url") info.urls.push_back(str);
                haveKey = false;
            }
            i = end;
            continue;
        }
        if (c == '{' || c == '[') {
            depth++;
            haveKey = false;
            if (depth > 64) return false;
        } else if (c == '}' || c == ']') {
            depth--;
            haveKey = false;
            if (depth < 0) return false;
            if (depth == 0) { closed = true; i++; break; }
        } else if (c == ',') {
            haveKey = false;
        }
        i++;
    }
    return closed && skipWs(j, i) == j.size();
}

// ------------------------------------------------------------------ versions
struct Version {
    std::vector<long> parts;
    std::string pre;   // "dev" in 2.1.2-dev
    bool ok;
};

// Accepts "AS5 v2.1.2-dev", "v2.1.2", "2.1.2" and the PS4 APP_VER style "02.12".
static Version parseVersion(const std::string& text) {
    Version v;
    v.ok = false;
    size_t i = skipWs(text, 0);
    if (text.size() - i >= 3 && (text[i] == 'A' || text[i] == 'a') && (text[i + 1] == 'S' || text[i + 1] == 's') &&
        text[i + 2] == '5' && (i + 3 == text.size() || text[i + 3] == ' '))
        i = skipWs(text, i + 3);
    if (i < text.size() && (text[i] == 'v' || text[i] == 'V')) i++;
    while (i < text.size() && isdigit((unsigned char)text[i]) && v.parts.size() < 4) {
        long n = 0;
        while (i < text.size() && isdigit((unsigned char)text[i])) {
            if (n < 100000) n = n * 10 + (text[i] - '0');
            i++;
        }
        v.parts.push_back(n);
        if (i + 1 < text.size() && text[i] == '.' && isdigit((unsigned char)text[i + 1])) i++;
        else break;
    }
    if (v.parts.empty()) return v;
    if (i < text.size() && text[i] == '-') {
        size_t j = i + 1;
        while (j < text.size() && text[j] != '+' && !isspace((unsigned char)text[j])) j++;
        v.pre = text.substr(i + 1, j - i - 1);
    }
    v.ok = true;
    return v;
}

// <0 when a is older than b, 0 when equal, >0 when newer. Numeric per part,
// so 2.1.10 > 2.1.9; a release without a suffix is newer than its -dev build.
static int compareVersions(const Version& a, const Version& b) {
    size_t n = a.parts.size() > b.parts.size() ? a.parts.size() : b.parts.size();
    for (size_t k = 0; k < n; k++) {
        long x = k < a.parts.size() ? a.parts[k] : 0;
        long y = k < b.parts.size() ? b.parts[k] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    if (a.pre == b.pre) return 0;
    if (a.pre.empty()) return 1;
    if (b.pre.empty()) return -1;
    return a.pre < b.pre ? -1 : 1;
}

// "AS5 v2.1.2-dev" -> "2.1.2-dev"
static std::string versionLabel(const std::string& name) {
    size_t i = 0;
    if (name.compare(0, 4, "AS5 ") == 0) i = 4;
    if (i < name.size() && (name[i] == 'v' || name[i] == 'V')) i++;
    return name.substr(i);
}

// ------------------------------------------------------------------ workers
// Workers touch only the updater's own state above (under g_mutex), never UI
// objects, so a worker that outlives the Settings screen is harmless.
static void checkWorker() {
    setState(CHECKING, "Checking GitHub Releases...");
    std::string body, error;
    uint64_t len = 0;
    int code = 0;
    bool tooBig = false;
    bool ok = httpGet(RELEASE_API, "application/vnd.github+json", [&](const void* p, size_t n) {
        if (body.size() + n > MAX_RELEASE_JSON) { tooBig = true; return false; }
        body.append((const char*)p, n);
        return true;
    }, len, code, error, true);
    if (!ok) {
        if (tooBig) error = "The release description from GitHub was too large";
        printf("[AS5 updater] check failed (HTTP %d): %s\n", code, error.c_str());
        setState(FAILED, error.empty() ? "Could not check for updates" : error);
        return;
    }
    ReleaseInfo info;
    if (!parseRelease(body, info)) {
        printf("[AS5 updater] invalid release JSON (%u bytes)\n", (unsigned)body.size());
        setState(FAILED, "GitHub sent an incomplete or invalid release description. Try again.");
        return;
    }
    std::string url;
    for (const auto& u : info.urls) {
        if (u.size() > 12 && u.compare(0, 8, "https://") == 0 && u.compare(u.size() - 4, 4, ".pkg") == 0) { url = u; break; }
    }
    std::string title = info.name.empty() ? info.tag : info.name;
    Version remote = parseVersion(title), local = parseVersion(CURRENT_VERSION);
    if (!remote.ok) {
        setState(FAILED, "The AS5 release \"" + title + "\" does not name a version");
        return;
    }
    std::string label = versionLabel(title);
    printf("[AS5 updater] installed %s, release %s, pkg %s\n", CURRENT_VERSION, label.c_str(),
           url.empty() ? "(none)" : url.c_str());
    int cmp = local.ok ? compareVersions(remote, local) : 1;
    if (cmp <= 0) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.state = CURRENT;
        g_status.version = label;
        g_status.message = cmp == 0 ? "You're up to date" : "You're up to date (this build is newer than the release)";
        return;
    }
    if (url.empty()) {
        setState(FAILED, "AS5 " + label + " is available, but its release has no PKG file yet");
        return;
    }
    setRelease(label, url);
}

static void downloadWorker(const std::string& url) {
    setState(DOWNLOADING, "Downloading update...");
    mkdir("/data/AS5", 0777);
    mkdir("/data/AS5/updates", 0777);
    FILE* f = fopen(PART_PATH, "wb");
    if (!f) { setState(FAILED, "Cannot create /data/AS5/updates"); return; }
    std::string error;
    uint64_t length = 0;
    int code = 0;
    bool ok = httpGet(url, "application/octet-stream", [&](const void* p, size_t n) {
        return fwrite(p, 1, n, f) == n;
    }, length, code, error, false);
    bool closed = fclose(f) == 0;
    if (ok && !closed) { ok = false; error = "Could not save downloaded data"; }
    if (ok) {
        struct stat st;
        if (stat(PART_PATH, &st) != 0 || st.st_size <= 4 || (length && (uint64_t)st.st_size != length)) {
            ok = false;
            error = "Downloaded file size did not match the server response";
        } else {
            FILE* check = fopen(PART_PATH, "rb");
            unsigned char magic[4] = {0, 0, 0, 0};
            size_t n = check ? fread(magic, 1, 4, check) : 0;
            if (check) fclose(check);
            if (n != 4 || magic[0] != 0x7f || magic[1] != 'C' || magic[2] != 'N' || magic[3] != 'T') {
                ok = false;
                error = "The downloaded file is not a valid PS4 PKG";
            }
        }
    }
    if (ok) {
        remove(PACKAGE_PATH);
        if (rename(PART_PATH, PACKAGE_PATH) != 0) { ok = false; error = "Could not finalize the PKG file"; }
    }
    if (!ok) {
        remove(PART_PATH);
        printf("[AS5 updater] download failed (HTTP %d): %s\n", code, error.c_str());
        setState(FAILED, error.empty() ? "Update download failed" : error);
    } else {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.state = DOWNLOADED;
        g_status.message = "Update downloaded. Ready for installation handoff.";
        g_status.packagePath = PACKAGE_PATH;
        g_status.hasPackage = true;
    }
}

struct Job {
    bool download;
    std::string url;
};

static void* workerEntry(void* arg) {
    std::unique_ptr<Job> job(static_cast<Job*>(arg));
    try {
        if (job->download) downloadWorker(job->url);
        else checkWorker();
    } catch (...) {
        setState(FAILED, job->download ? "Download stopped after an internal error"
                                       : "Update check stopped after an internal error");
        printf("[AS5 updater] worker threw an exception\n");
    }
    g_busy.store(false);   // always released, whatever happened above
    return nullptr;
}

// Starts a detached kernel thread with a stack big enough for the SCE HTTP/SSL
// calls. Takes ownership of `job`.
static bool startWorker(Job* job) {
    if (!job) return false;
    OrbisPthreadAttr attr;
    int r = scePthreadAttrInit(&attr);
    if (r < 0) {
        printf("[AS5 updater] scePthreadAttrInit: 0x%08X\n", (unsigned)r);
        delete job;
        return false;
    }
    scePthreadAttrSetstacksize(&attr, WORKER_STACK);
    OrbisPthread thread;
    r = scePthreadCreate(&thread, &attr, workerEntry, job, "AS5Updater");
    scePthreadAttrDestroy(&attr);
    if (r < 0) {
        printf("[AS5 updater] scePthreadCreate: 0x%08X\n", (unsigned)r);
        delete job;
        return false;
    }
    scePthreadDetach(thread);
    return true;
}

bool checkAsync() {
    bool expected = false;
    if (!g_busy.compare_exchange_strong(expected, true)) return false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.state = CHECKING;
        g_status.message = "Starting update check";
        g_status.received = g_status.total = 0;
    }
    Job* job = new (std::nothrow) Job();
    if (job) job->download = false;
    if (!startWorker(job)) {
        setState(FAILED, "Could not start the update check");
        g_busy.store(false);
        return false;
    }
    return true;
}

bool downloadAsync() {
    bool expected = false;
    if (!g_busy.compare_exchange_strong(expected, true)) return false;
    std::string url;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_status.state != AVAILABLE || g_downloadUrl.empty()) {
            g_busy.store(false);
            return false;
        }
        url = g_downloadUrl;
        g_status.state = DOWNLOADING;
        g_status.message = "Starting download";
        g_status.received = g_status.total = 0;
    }
    Job* job = new (std::nothrow) Job();
    if (job) { job->download = true; job->url = url; }
    if (!startWorker(job)) {
        setState(FAILED, "Could not start the download");
        g_busy.store(false);
        return false;
    }
    return true;
}

} // namespace updater
} // namespace as5
