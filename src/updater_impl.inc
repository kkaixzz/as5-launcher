// AS5 in-app updater. Uses the OpenOrbis SceNet/SceSsl/SceHttp APIs.
// TLS certificate verification is left enabled; AS5 never installs a custom
// "accept every certificate" callback.
//
// Crash fix: the workers used to run on std::thread, which gets the PS4 default
// thread stack of 64 KiB, and httpGet() put a 64 KiB read buffer on that stack.
// Pressing "Check for updates" overflowed the worker's stack and took AS5 down.
// Workers now run on a kernel thread with an explicit 256 KiB stack, and the
// read buffer lives on the heap.
//
// Download fix: on a PS4, "Download update" ended with "Couldn't reach GitHub.
// Check the console's internet connection" while the update check on the same
// network worked. That message only came from a failed sceHttpSendRequest. The
// check talks to api.github.com alone. The PKG link
// (github.com/.../releases/download/...) answers with a redirect to
// release-assets.githubusercontent.com, a different host whose certificate is
// issued by a different CA (Let's Encrypt, Generation Y chain), and libSceHttp
// followed that redirect by itself inside sceHttpSendRequest. A failure on
// either host was reported as the same vague error, without host or step.
// Downloads now:
//  - follow redirects one request at a time (libSceHttp auto-redirect off), so
//    a failure names its host;
//  - accept larger response headers (github.com redirects carry long headers);
//  - after a TLS or certificate failure, add the Let's Encrypt certificates in
//    update_certs.h to libSceHttp's trusted CAs and retry that request once.
//    The console's own CA list stays in use and verification stays on;
//  - show the failing step, host, HTTP status and SCE error code in Settings >
//    Updates and write every request to /data/AS5/update.log.
// The SSL, HTTP and net pools are larger, with the earlier sizes as fallback.
#include "updater.h"
#include "update_certs.h"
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
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

namespace as5 {
namespace updater {

// as5-rebuild publishes every CI build to the pre-release tagged as5-rebuild-latest.
// /releases/latest ignores pre-releases, so it would answer 404 for this repo.
static const char* RELEASE_API =
    "https://api.github.com/repos/kkaixzz/as5-launcher/releases/tags/as5-rebuild-latest";
static const char* PACKAGE_PATH = "/data/AS5/updates/AS5.pkg";
static const char* PART_PATH = "/data/AS5/updates/AS5.pkg.part";
static const char* UPDATE_LOG = "/data/AS5/update.log";
static const char* CURRENT_VERSION = AS5_VERSION_STRING;              // from the Makefile
static const char* USER_AGENT = "AS5-Updater/" AS5_VERSION_STRING;   // GitHub's API requires one
static const size_t WORKER_STACK = 256 * 1024;
static const size_t READ_CHUNK = 16 * 1024;
static const size_t MAX_RELEASE_JSON = 1024 * 1024;
static const size_t RESPONSE_HEADER_MAX = 32 * 1024;   // libSceHttp's default is about 5000 bytes
static const long UPDATE_LOG_MAX = 256 * 1024;
static const int MAX_REDIRECTS = 5;
static const uint32_t CONNECT_TIMEOUT_US = 15u * 1000u * 1000u;
static const uint32_t RESOLVE_TIMEOUT_US = 10u * 1000u * 1000u;
static const uint32_t SEND_TIMEOUT_US = 15u * 1000u * 1000u;
// Pool sizes are tried in order; the last one is what earlier builds used.
static const int NET_POOL_SIZES[] = { 256 * 1024, 16 * 1024 };
static const size_t SSL_POOL_SIZES[] = { 1024 * 1024, SSL_POOLSIZE };
static const size_t HTTP_POOL_SIZES[] = { 1024 * 1024, LIBHTTP_POOLSIZE };

static std::mutex g_mutex;
static std::atomic<bool> g_busy(false);
static std::string g_downloadUrl;
static Status g_status = { IDLE, "", "Not checked yet", "", 0, 0, false, "" };

static void setState(State s, const std::string& message) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status.state = s;
    g_status.message = message;
    if (s != FAILED) g_status.detail.clear();
}
static void setFailed(const std::string& message, const std::string& detail) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status.state = FAILED;
    g_status.message = message;
    g_status.detail = detail;
}
static void setRelease(const std::string& version, const std::string& url) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_downloadUrl = url;
    g_status.version = version;
    g_status.message = "Update available: " + version;
    g_status.state = AVAILABLE;
    g_status.hasPackage = false;
    g_status.detail.clear();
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

// ------------------------------------------------------------------ log
// /data/AS5/update.log: one line per step of every check and download. Only
// hosts, paths, sizes and result codes are written. URLs are logged without
// their query string, which holds GitHub's short-lived download token.
static std::mutex g_logMutex;

static void ulog(const char* fmt, ...) {
    char b[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    printf("[AS5 updater] %s\n", b);
    std::lock_guard<std::mutex> lock(g_logMutex);
    FILE* f = fopen(UPDATE_LOG, "a");
    if (!f) return;
    char ts[40] = "";
    time_t now = time(NULL);
    struct tm t;
    if (gmtime_r(&now, &t)) strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S UTC", &t);
    fprintf(f, "%s  %s\n", ts, b);
    fclose(f);
}

static void ulogStart(const char* what) {
    if (mkdir("/data/AS5", 0755) != 0 && errno != EEXIST) {
        const int err = errno;
        ulog("mkdir /data/AS5: errno %d (%s)", err, strerror(err));
    }
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        struct stat st;
        if (stat(UPDATE_LOG, &st) == 0 && st.st_size > UPDATE_LOG_MAX) remove(UPDATE_LOG);
    }
    ulog("---- %s: AS5 %s, build %s", what, AS5_VERSION_STRING, AS5_BUILD_COMMIT);
}

static std::string codeText(const std::string& what, int code) {
    char b[24];
    snprintf(b, sizeof(b), " (0x%08X)", (unsigned)code);
    return what + b;
}

static std::string hostOf(const std::string& url) {
    size_t s = url.find("://");
    size_t b = s == std::string::npos ? 0 : s + 3;
    size_t e = url.find_first_of("/?#", b);
    return url.substr(b, e == std::string::npos ? std::string::npos : e - b);
}

static std::string withoutQuery(const std::string& url) {
    size_t q = url.find_first_of("?#");
    return q == std::string::npos ? url : url.substr(0, q);
}

// Names of the libSceHttp error codes a transfer can end with (Sony SDK names).
static const char* sceErrorName(int code) {
    switch ((uint32_t)code) {
    case 0x80431022u: return "SCE_HTTP_ERROR_OUT_OF_MEMORY";
    case 0x80431063u: return "SCE_HTTP_ERROR_NETWORK";
    case 0x80431064u: return "SCE_HTTP_ERROR_BAD_RESPONSE";
    case 0x80431068u: return "SCE_HTTP_ERROR_TIMEOUT";
    case 0x80431072u: return "SCE_HTTP_ERROR_CHUNK_ENC";
    case 0x80431073u: return "SCE_HTTP_ERROR_TOO_LARGE_RESPONSE_HEADER";
    case 0x80431075u: return "SCE_HTTP_ERROR_SSL";
    case 0x80431080u: return "SCE_HTTP_ERROR_ABORTED";
    case 0x80435060u: return "SCE_HTTPS_ERROR_CERT";
    case 0x80435061u: return "SCE_HTTPS_ERROR_HANDSHAKE";
    case 0x80435062u: return "SCE_HTTPS_ERROR_IO";
    case 0x80435063u: return "SCE_HTTPS_ERROR_INTERNAL";
    case 0x80435064u: return "SCE_HTTPS_ERROR_PROXY";
    }
    if (((uint32_t)code & 0xFFFFFF00u) == 0x80436000u) return "SCE_HTTP_ERROR_RESOLVER (DNS)";
    return "";
}

static bool isTlsError(int code) {
    uint32_t c = (uint32_t)code;
    return c == 0x80431075u || (c & 0xFFFFFF00u) == 0x80435000u;
}

// The on-screen message for a request that failed before any HTTP status arrived.
static std::string sendErrorText(const std::string& host, int code) {
    uint32_t c = (uint32_t)code;
    std::string what;
    if (c == 0x80435060u) what = "The console did not accept the security certificate of " + host;
    else if (isTlsError(code)) what = "The secure connection (TLS) to " + host + " failed";
    else if ((c & 0xFFFFFF00u) == 0x80436000u) what = "The console could not look up " + host + " (DNS)";
    else if (c == 0x80431068u) what = host + " did not answer in time";
    else if (c == 0x80431073u) what = host + " sent larger response headers than the console accepts";
    else if (c == 0x80431022u) what = "The console ran out of network memory talking to " + host;
    else what = "Couldn't connect to " + host + ". Check the console's internet connection";
    return codeText(what, code);
}

// What failed, for the screen (Status::detail) and the log.
struct Failure {
    std::string step;     // what was being done when it failed
    std::string host;     // host of that request
    int request;          // 1 = the URL itself, 2 = its first redirect target, ...
    int httpCode;         // 0 = no HTTP status was received
    int sceCode;          // SCE error code, 0 = none
    int sslError;         // sceHttpsGetSslError after a TLS failure
    uint32_t sslDetail;
    int netErrno;         // sceHttpGetLastErrno
    bool certRetry;       // retried after loading the bundled CA certificates
    int certLoad;         // sceHttpsLoadCert result for that retry
    Failure() : request(0), httpCode(0), sceCode(0), sslError(0), sslDetail(0), netErrno(0),
                certRetry(false), certLoad(0) {}
};

static std::string failureDetail(const Failure& f) {
    char b[160];
    std::string s = "Step: " + (f.step.empty() ? std::string("unknown") : f.step);
    if (f.request > 0) s += " (request " + std::to_string(f.request) + (f.request > 1 ? ", after a redirect)" : ")");
    s += "; host: " + (f.host.empty() ? std::string("-") : f.host);
    s += "; HTTP status: " + (f.httpCode ? std::to_string(f.httpCode) : std::string("none"));
    if (f.sceCode) {
        const char* name = sceErrorName(f.sceCode);
        snprintf(b, sizeof(b), "; SCE error: 0x%08X%s%s", (unsigned)f.sceCode, name[0] ? " " : "", name);
        s += b;
    } else {
        s += "; SCE error: none";
    }
    if (f.sslError || f.sslDetail) {
        snprintf(b, sizeof(b), "; TLS error %d, detail flags 0x%08X", f.sslError, (unsigned)f.sslDetail);
        s += b;
    }
    if (f.netErrno) s += "; socket errno " + std::to_string(f.netErrno);
    if (f.certRetry) {
        snprintf(b, sizeof(b), "; retried with AS5's bundled Let's Encrypt certificates (load result 0x%08X)",
                 (unsigned)f.certLoad);
        s += b;
    }
    return s;
}

// ------------------------------------------------------------------ network
// Modules, libnet, SSL, the net pool and the HTTP context are set up once and
// kept for the life of the process. Only templates, connections and requests
// are created per transfer. A failed step is retried on the next check.
static std::mutex g_netMutex;
static bool g_modulesLoaded = false, g_netReady = false;
static int g_ssl = -1, g_pool = -1, g_http = -1;
static bool g_certsTried = false;
static int g_certsResult = 0;

static bool netInit(int& http, std::string& error, int& failCode) {
    std::lock_guard<std::mutex> lock(g_netMutex);
    failCode = 0;
    if (g_http >= 0) { http = g_http; return true; }
    if (!g_modulesLoaded) {
        int n = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET);
        int s = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL);
        int h = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP);
        ulog("modules: net 0x%08X, ssl 0x%08X, http 0x%08X", (unsigned)n, (unsigned)s, (unsigned)h);
        int bad = n < 0 ? n : (s < 0 ? s : (h < 0 ? h : 0));
        if (bad < 0) {
            failCode = bad;
            error = codeText("The console's network modules could not be loaded", bad);
            return false;
        }
        g_modulesLoaded = true;
    }
    if (!g_netReady) {
        int r = sceNetInit();
        if (r < 0) {
            failCode = r;
            error = codeText("Network start-up failed", r);
            ulog("sceNetInit: 0x%08X", (unsigned)r);
            return false;
        }
        g_netReady = true;
    }
    if (g_ssl < 0) {
        int r = -1;
        for (size_t size : SSL_POOL_SIZES) {
            r = sceSslInit(size);
            ulog("sceSslInit(%u KiB): 0x%08X", (unsigned)(size / 1024), (unsigned)r);
            if (r >= 0) break;
        }
        if (r < 0) {
            failCode = r;
            error = codeText("Secure connection start-up failed", r);
            return false;
        }
        g_ssl = r;
    }
    if (g_pool < 0) {
        int r = -1;
        for (int size : NET_POOL_SIZES) {
            r = sceNetPoolCreate("AS5Updater", size, 0);
            ulog("sceNetPoolCreate(%d KiB): 0x%08X", size / 1024, (unsigned)r);
            if (r >= 0) break;
        }
        if (r < 0) {
            failCode = r;
            error = codeText("Network memory could not be reserved", r);
            return false;
        }
        g_pool = r;
    }
    int r = -1;
    for (size_t size : HTTP_POOL_SIZES) {
        r = sceHttpInit(g_pool, g_ssl, size);
        ulog("sceHttpInit(%u KiB): 0x%08X", (unsigned)(size / 1024), (unsigned)r);
        if (r >= 0) break;
    }
    if (r < 0) {
        failCode = r;
        error = codeText("HTTP start-up failed", r);
        return false;
    }
    g_http = r;
    http = g_http;
    return true;
}

// OpenOrbis declares these three without parameters. Their libSceHttp
// signatures (as in Sony's SDK and the other PS4/Vita homebrew SDKs) are:
//   int sceHttpSetAutoRedirect(int id, int enable);
//   int sceHttpSetResponseHeaderMaxSize(int id, size_t size);
//   int sceHttpsGetSslError(int id, int *errNum, uint32_t *detail);
typedef int32_t (*SetAutoRedirectFn)(int32_t, int32_t);
typedef int32_t (*SetHeaderMaxFn)(int32_t, size_t);
typedef int32_t (*GetSslErrorFn)(int32_t, int32_t*, uint32_t*);

static int32_t httpSetAutoRedirect(int32_t id, int32_t enable) {
    return reinterpret_cast<SetAutoRedirectFn>(&sceHttpSetAutoRedirect)(id, enable);
}
static int32_t httpSetResponseHeaderMaxSize(int32_t id, size_t size) {
    return reinterpret_cast<SetHeaderMaxFn>(&sceHttpSetResponseHeaderMaxSize)(id, size);
}
static int32_t httpsGetSslError(int32_t id, int32_t* err, uint32_t* detail) {
    return reinterpret_cast<GetSslErrorFn>(&sceHttpsGetSslError)(id, err, detail);
}

// libSceHttp's certificate record (SceSslData): { char *ptr; size_t size; }.
// sceHttpsLoadCert takes an array of pointers to these, with CR LF PEM text.
struct SslData {
    const char* ptr;
    size_t size;
};

// Adds the CAs from update_certs.h to the HTTP context's trusted list, once per
// run. The console's own CA list stays in use and verification stays on.
static int loadBundledCerts(int http) {
    std::lock_guard<std::mutex> lock(g_netMutex);
    if (g_certsTried) return g_certsResult;
    g_certsTried = true;
    // libSceHttp may keep these pointers for the life of the context, so the
    // records are static and the PEM text is in static read-only storage.
    static SslData records[UPDATE_CERT_COUNT];
    static const SslData* list[UPDATE_CERT_COUNT];
    for (int i = 0; i < UPDATE_CERT_COUNT; i++) {
        records[i].ptr = UPDATE_CERTS[i].pem;
        records[i].size = strlen(UPDATE_CERTS[i].pem);
        list[i] = &records[i];
        ulog("  CA %d: %s (%u bytes)", i + 1, UPDATE_CERTS[i].name, (unsigned)records[i].size);
    }
    g_certsResult = sceHttpsLoadCert(http, UPDATE_CERT_COUNT, (void*)list, NULL, NULL);
    return g_certsResult;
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

enum HopResult { HOP_DONE, HOP_REDIRECT, HOP_FAILED };

// One HTTPS request. Fills `f` (host, HTTP status, step and codes on failure)
// and `next` on a redirect. Every SCE handle created here is released before
// returning, on success and on every error path.
static HopResult runHop(int http, const std::string& url, const char* accept, bool download, bool releaseQuery,
                        std::vector<unsigned char>& buffer, const std::function<bool(const void*, size_t)>& sink,
                        uint64_t& contentLength, std::string& next, Failure& f, std::string& error) {
    f.host = hostOf(url);
    struct Handles {
        int tpl = -1, conn = -1, req = -1;
        ~Handles() {
            if (req >= 0) sceHttpDeleteRequest(req);
            if (conn >= 0) sceHttpDeleteConnection(conn);
            if (tpl >= 0) sceHttpDeleteTemplate(tpl);
        }
    } handles;
    const int tpl = handles.tpl = sceHttpCreateTemplate(http, USER_AGENT, ORBIS_HTTP_VERSION_1_1, 1);
    if (tpl < 0) {
        f.step = "prepare request (template)";
        f.sceCode = tpl;
        error = codeText("Could not prepare the HTTPS request", tpl);
        return HOP_FAILED;
    }
    sceHttpSetConnectTimeOut(tpl, CONNECT_TIMEOUT_US);
    sceHttpSetResolveTimeOut(tpl, RESOLVE_TIMEOUT_US);
    sceHttpSetSendTimeOut(tpl, SEND_TIMEOUT_US);
    if (download) {
        // Redirects are followed by httpGet(), one request per host, so a
        // failure names its host instead of disappearing inside libSceHttp.
        int a = httpSetAutoRedirect(tpl, 0);
        int h = httpSetResponseHeaderMaxSize(tpl, RESPONSE_HEADER_MAX);
        if (a < 0 || h < 0)
            ulog("  request options: auto redirect off 0x%08X, header limit 0x%08X", (unsigned)a, (unsigned)h);
    }
    const int conn = handles.conn = sceHttpCreateConnectionWithURL(tpl, url.c_str(), true);
    if (conn < 0) {
        f.step = "prepare request (connection)";
        f.sceCode = conn;
        error = codeText("Could not open an HTTPS connection to " + f.host, conn);
        return HOP_FAILED;
    }
    const int req = handles.req = sceHttpCreateRequestWithURL(conn, ORBIS_METHOD_GET, url.c_str(), 0);
    if (req < 0) {
        f.step = "prepare request";
        f.sceCode = req;
        error = codeText("Could not create the HTTPS request", req);
        return HOP_FAILED;
    }
    if (accept) sceHttpAddRequestHeader(req, "Accept", accept, 0);
    HopResult result = HOP_FAILED;
    int code = 0;
    int r = sceHttpSendRequest(req, NULL, 0);
    if (r < 0) {
        // DNS lookup, TCP connect, the TLS handshake and sending all happen here.
        f.step = "connect and send (DNS, TCP, TLS)";
        f.sceCode = r;
        int en = 0;
        if (sceHttpGetLastErrno(req, &en) >= 0) f.netErrno = en;
        if (isTlsError(r)) {
            int32_t se = 0;
            uint32_t sd = 0;
            if (httpsGetSslError(req, &se, &sd) >= 0) { f.sslError = se; f.sslDetail = sd; }
        }
        error = sendErrorText(f.host, r);
    } else if ((r = sceHttpGetStatusCode(req, &code)) < 0) {
        f.step = "read HTTP status";
        f.sceCode = r;
        error = codeText(f.host + " sent no valid response", r);
    } else {
        f.httpCode = code;
        if (isRedirect(code)) {
            next = headerLocation(req);
            if (next.compare(0, 8, "https://") != 0) {
                f.step = "follow redirect";
                error = f.host + " sent a redirect without a valid https:// destination";
            } else {
                result = HOP_REDIRECT;
            }
        } else if (code != 200) {
            f.step = "HTTP status";
            error = httpError(code, releaseQuery);
        } else {
            int lenType = ORBIS_HTTP_CONTENTLEN_NOT_FOUND;
            size_t length = 0;
            contentLength = 0;
            const int lengthRc = sceHttpGetResponseContentLength(req, &lenType, &length);
            if (lengthRc == 0 && lenType == ORBIS_HTTP_CONTENTLEN_EXIST)
                contentLength = (uint64_t)length;
            if (download && contentLength <= 4) {
                f.step = "read package length";
                if (lengthRc < 0) f.sceCode = lengthRc;
                error = "GitHub did not provide a valid PKG length";
                ulog("package length: rc 0x%08X, type %d, bytes %llu", (unsigned)lengthRc, lenType,
                     (unsigned long long)contentLength);
                return HOP_FAILED;
            }
            uint64_t received = 0, reads = 0;
            constexpr uint64_t logInterval = 1024 * 1024;
            for (;;) {
                const int32_t count = sceHttpReadData(req, buffer.data(), (uint32_t)buffer.size());
                ++reads;
                if (download && count <= 0)
                    ulog("body end: read #%llu rc %d (0x%08X), received %llu / %llu bytes",
                         (unsigned long long)reads, count, (unsigned)count,
                         (unsigned long long)received, (unsigned long long)contentLength);
                if (count < 0) {
                    f.step = "receive data";
                    f.sceCode = count;
                    int en = 0;
                    if (sceHttpGetLastErrno(req, &en) >= 0) f.netErrno = en;
                    error = codeText("The connection to " + f.host + " was interrupted after " +
                                     std::to_string(received) + " bytes", count);
                    break;
                }
                if (count == 0) {
                    if (contentLength && received != contentLength) {
                        f.step = "receive data";
                        error = "The response from " + f.host + " was incomplete (" + std::to_string(received) +
                                " of " + std::to_string(contentLength) + " bytes)";
                    } else {
                        result = HOP_DONE;
                    }
                    break;
                }
                // A positive short read is data, never EOF. Bound the sink before using it.
                if ((size_t)count > buffer.size() || (uint64_t)count > UINT64_MAX - received ||
                    (download && received + (uint64_t)count > contentLength)) {
                    f.step = "receive data";
                    error = "The response exceeded the expected download size or buffer";
                    ulog("invalid body read #%llu: %d bytes after %llu / %llu bytes",
                         (unsigned long long)reads, count, (unsigned long long)received,
                         (unsigned long long)contentLength);
                    break;
                }
                if (!sink(buffer.data(), (size_t)count)) {
                    f.step = "write file";
                    error = "Could not save downloaded data";
                    break;
                }
                const uint64_t oldReceived = received;
                received += (uint64_t)count;
                setProgress(received, contentLength);
                if (download && (reads == 1 || received / logInterval != oldReceived / logInterval))
                    ulog("body progress: read #%llu returned %d, saved %llu / %llu bytes",
                         (unsigned long long)reads, count, (unsigned long long)received,
                         (unsigned long long)contentLength);
            }
        }
    }
    return result;
}

// GET `initialUrl` and stream the body into `sink`. Downloads (releaseQuery
// false) follow redirects here, one logged request per host, and retry a
// request once with the bundled CA certificates after a TLS failure.
static bool httpGet(const std::string& initialUrl, const char* accept,
                    const std::function<bool(const void*, size_t)>& sink,
                    uint64_t& contentLength, int& httpCode, std::string& error, Failure& f, bool releaseQuery) {
    contentLength = 0;
    httpCode = 0;
    f = Failure();
    int http = -1, initCode = 0;
    if (!netInit(http, error, initCode)) {
        f.step = "network start-up";
        f.sceCode = initCode;
        ulog("network start-up failed: %s", error.c_str());
        return false;
    }
    const bool download = !releaseQuery;
    std::vector<unsigned char> buffer(READ_CHUNK);   // heap, never the worker's stack
    std::string url = initialUrl;
    bool certRetried = false;
    int certLoad = 0;
    int redirects = 0;
    for (;;) {
        Failure hop;
        hop.request = redirects + 1;
        std::string next;
        HopResult r = runHop(http, url, accept, download, releaseQuery, buffer, sink, contentLength, next, hop, error);
        hop.certRetry = certRetried;
        hop.certLoad = certLoad;
        httpCode = hop.httpCode;
        char codeBuf[32] = "";
        if (hop.sceCode) snprintf(codeBuf, sizeof(codeBuf), ", SCE 0x%08X", (unsigned)hop.sceCode);
        ulog("request %d: %s -> HTTP %d%s%s%s", hop.request, withoutQuery(url).c_str(), hop.httpCode, codeBuf,
             r == HOP_REDIRECT ? ", redirect to " : (r == HOP_DONE ? ", done" : ", failed: "),
             r == HOP_REDIRECT ? hostOf(next).c_str() : (r == HOP_DONE ? "" : error.c_str()));
        if (r == HOP_DONE) return true;
        if (r == HOP_REDIRECT) {
            if (++redirects > MAX_REDIRECTS) {
                f = hop;
                f.step = "follow redirect";
                error = "GitHub redirected too many times";
                return false;
            }
            url = next;
            continue;
        }
        if (download && !certRetried && hop.httpCode == 0 && isTlsError(hop.sceCode)) {
            // The console refused the TLS session with this host. Add the bundled
            // Let's Encrypt CAs to the trusted list and try this request once more.
            certRetried = true;
            certLoad = loadBundledCerts(http);
            ulog("TLS failure with %s (TLS error %d, detail 0x%08X): bundled CA certificates loaded, result 0x%08X",
                 hop.host.c_str(), hop.sslError, (unsigned)hop.sslDetail, (unsigned)certLoad);
            if (certLoad >= 0) {
                contentLength = 0;
                continue;
            }
            hop.certRetry = true;
            hop.certLoad = certLoad;
        }
        f = hop;
        return false;
    }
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
    ulogStart("update check");
    setState(CHECKING, "Checking GitHub Releases...");
    std::string body, error;
    uint64_t len = 0;
    int code = 0;
    bool tooBig = false;
    Failure fail;
    bool ok = httpGet(RELEASE_API, "application/vnd.github+json", [&](const void* p, size_t n) {
        if (body.size() + n > MAX_RELEASE_JSON) { tooBig = true; return false; }
        body.append((const char*)p, n);
        return true;
    }, len, code, error, fail, true);
    if (!ok) {
        if (tooBig) {
            error = "The release description from GitHub was too large";
            fail.step = "read release description";
        }
        std::string detail = failureDetail(fail);
        ulog("check failed: %s | %s", error.c_str(), detail.c_str());
        setFailed(error.empty() ? "Could not check for updates" : error, detail);
        return;
    }
    ReleaseInfo info;
    if (!parseRelease(body, info)) {
        ulog("invalid release JSON (%u bytes)", (unsigned)body.size());
        setFailed("GitHub sent an incomplete or invalid release description. Try again.",
                  "Step: read release description; " + std::to_string(body.size()) + " bytes from api.github.com");
        return;
    }
    std::string url;
    for (const auto& u : info.urls) {
        if (u.size() > 12 && u.compare(0, 8, "https://") == 0 && u.compare(u.size() - 4, 4, ".pkg") == 0) { url = u; break; }
    }
    std::string title = info.name.empty() ? info.tag : info.name;
    Version remote = parseVersion(title), local = parseVersion(CURRENT_VERSION);
    if (!remote.ok) {
        ulog("release title without a version: %s", title.c_str());
        setState(FAILED, "The AS5 release \"" + title + "\" does not name a version");
        return;
    }
    std::string label = versionLabel(title);
    ulog("installed %s, release %s, pkg %s", CURRENT_VERSION, label.c_str(),
         url.empty() ? "(none)" : withoutQuery(url).c_str());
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

static std::string fileError(const char* step, const char* path, int err) {
    return std::string("Step: ") + step + " " + path + "; errno " + std::to_string(err) + " (" + strerror(err) + ")";
}

static void downloadWorker(const std::string& url) {
    ulogStart("update download");
    ulog("package %s", withoutQuery(url).c_str());
    setState(DOWNLOADING, "Downloading update...");
    if (mkdir("/data/AS5/updates", 0755) != 0 && errno != EEXIST) {
        const auto detail = fileError("mkdir", "/data/AS5/updates", errno);
        ulog("%s", detail.c_str());
        setFailed("Cannot create the update directory", detail);
        return;
    }
    // Discard an old partial without touching the last completed package.
    if (unlink(PART_PATH) != 0 && errno != ENOENT) {
        const auto detail = fileError("remove stale partial", PART_PATH, errno);
        ulog("%s", detail.c_str());
        setFailed("Cannot clear the previous partial update", detail);
        return;
    }
    struct Partial {
        int fd;
        bool active;
        ~Partial() {
            if (fd >= 0 && close(fd) != 0) {
                const int err = errno;
                ulog("close %s: errno %d (%s)", PART_PATH, err, strerror(err));
            }
            if (active && unlink(PART_PATH) != 0 && errno != ENOENT) {
                const int err = errno;
                ulog("unlink %s: errno %d (%s)", PART_PATH, err, strerror(err));
            }
        }
    } part{open(PART_PATH, O_CREAT | O_EXCL | O_RDWR, 0600), false};
    if (part.fd < 0) {
        const auto detail = fileError("create", PART_PATH, errno);
        ulog("%s", detail.c_str());
        setFailed("Cannot create the partial update file", detail);
        return;
    }
    part.active = true;
    const int fd = part.fd;
    std::string error, detail;
    uint64_t length = 0, written = 0;
    int code = 0, writeErr = 0;
    Failure fail;
    bool ok = httpGet(url, "application/octet-stream", [&](const void* p, size_t n) {
        const auto* bytes = static_cast<const unsigned char*>(p);
        while (n) {
            const ssize_t w = write(fd, bytes, n);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) { writeErr = w < 0 ? errno : EIO; return false; }
            written += (uint64_t)w;
            bytes += w;
            n -= (size_t)w;
        }
        return true;
    }, length, code, error, fail, false);
    auto failFile = [&](const char* step, int err) {
        ok = false;
        error = "Could not save or verify the downloaded package";
        detail = fileError(step, PART_PATH, err);
    };
    if (!ok) {
        detail = failureDetail(fail);
        if (writeErr) detail += "; " + fileError("write", PART_PATH, writeErr);
    }
    if (ok) {
        int rc;
        do { rc = fsync(fd); } while (rc < 0 && errno == EINTR);
        if (rc != 0) failFile("fsync", errno);
    }
    if (ok) {
        // Avoid relying on the platform's libc struct stat layout for PKG size.
        // An independent 64-bit file offset must agree with both transport and writes.
        const off_t have = lseek(fd, 0, SEEK_END);
        if (have < 0) failFile("seek to end", errno);
        else {
            ulog("verify size: file %llu, writes %llu, server %llu bytes",
                 (unsigned long long)have, (unsigned long long)written, (unsigned long long)length);
            if (length <= 4 || written != length || (uint64_t)have != length) {
                ok = false;
                error = "Downloaded file size did not match the server response";
                detail = "Step: verify size; file " + std::to_string(have) + ", writes " + std::to_string(written) +
                         ", server " + std::to_string(length) + " bytes";
            }
        }
    }
    if (ok && lseek(fd, 0, SEEK_SET) < 0) failFile("rewind", errno);
    if (ok) {
        unsigned char magic[4] = {};
        size_t n = 0;
        while (n < sizeof(magic)) {
            const ssize_t r = read(fd, magic + n, sizeof(magic) - n);
            if (r < 0 && errno == EINTR) continue;
            if (r < 0) { failFile("read PKG header", errno); break; }
            if (r == 0) break;
            n += (size_t)r;
        }
        if (ok && (n != sizeof(magic) || memcmp(magic, "\x7f" "CNT", sizeof(magic)) != 0)) {
            ok = false;
            error = "The downloaded file is not a valid PS4 PKG";
            char b[128];
            snprintf(b, sizeof(b), "Step: verify PKG header; %u bytes: %02X %02X %02X %02X (expected 7F 43 4E 54)",
                     (unsigned)n, magic[0], magic[1], magic[2], magic[3]);
            detail = b;
        }
    }
    part.fd = -1;
    if (close(fd) != 0) {
        const int err = errno;
        if (ok) failFile("close", err);
        else ulog("%s", fileError("close", PART_PATH, err).c_str());
    }
    if (ok && rename(PART_PATH, PACKAGE_PATH) != 0) {
        ok = false;
        error = "Could not finalize the PKG file";
        detail = fileError("rename to", PACKAGE_PATH, errno);
    }
    if (!ok) {
        ulog("download failed after %llu bytes written: %s | %s", (unsigned long long)written, error.c_str(), detail.c_str());
        setFailed(error.empty() ? "Update download failed" : error, detail);
        return;
    }
    part.active = false;
    ulog("download complete: %llu bytes saved as %s", (unsigned long long)written, PACKAGE_PATH);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status.state = DOWNLOADED;
    g_status.message = "Update downloaded. Ready for installation handoff.";
    g_status.packagePath = PACKAGE_PATH;
    g_status.hasPackage = true;
    g_status.detail.clear();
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
        g_status.detail.clear();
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
        g_status.detail.clear();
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
