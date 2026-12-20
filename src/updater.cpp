// AS5 updater entry point.
//
// The update check and the PKG download live, unchanged, in updater_impl.inc.
// That code was moved there byte for byte so that one shared HTTPS GET could be
// added below without retyping or touching any of it: the update check, the
// download, TLS verification, the .part file checks and /data/AS5/update.log
// behave exactly as before.
#include "updater_impl.inc"

namespace as5 {
namespace updater {

// ------------------------------------------------------------------ shared GET
// One HTTPS GET into memory for other AS5 features (the optional RAWG game
// database used by My games). It reuses the updater's network set-up, with TLS
// certificate verification left on. After a TLS failure it adds the bundled CA
// certificates once and retries, as update downloads do; the console's own CA
// list stays in use.
// It is refused while an update check or download runs, and an update check is
// refused while it runs, so the two never use the HTTP context at the same time.
// Each request is written to /data/AS5/update.log WITHOUT the URL's query
// string, which is where an API key goes, so a key never reaches the log.
// Blocking: call it from a worker thread with a large stack (256 KiB).
bool fetchHttps(const std::string& url, const char* accept, size_t maxBytes, std::string& body,
                int& httpCode, std::string& error) {
    body.clear();
    httpCode = 0;
    error.clear();
    if (url.compare(0, 8, "https://") != 0) {
        error = "Only https:// addresses are allowed";
        return false;
    }
    bool expected = false;
    if (!g_busy.compare_exchange_strong(expected, true)) {
        error = "An AS5 update check or download is running. Try again when it has finished.";
        return false;
    }
    // The transfer loop reports progress into the updater's status; keep the
    // updater's own numbers.
    uint64_t keepReceived = 0, keepTotal = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        keepReceived = g_status.received;
        keepTotal = g_status.total;
    }
    bool ok = false;
    try {
        ulogStart("web request");
        ulog("GET %s", withoutQuery(url).c_str());
        bool tooBig = false;
        uint64_t len = 0;
        Failure fail;
        auto sink = [&](const void* p, size_t n) {
            if (body.size() + n > maxBytes) { tooBig = true; return false; }
            body.append((const char*)p, n);
            return true;
        };
        ok = httpGet(url, accept, sink, len, httpCode, error, fail, true);
        if (!ok && !tooBig && fail.httpCode == 0 && isTlsError(fail.sceCode)) {
            int http = -1, initCode = 0;
            std::string initError;
            if (netInit(http, initError, initCode)) {
                int certLoad = loadBundledCerts(http);
                ulog("TLS failure with %s: bundled CA certificates loaded, result 0x%08X", fail.host.c_str(),
                     (unsigned)certLoad);
                if (certLoad >= 0) {
                    body.clear();
                    error.clear();
                    ok = httpGet(url, accept, sink, len, httpCode, error, fail, true);
                }
            }
        }
        if (!ok && tooBig) error = "The answer was larger than AS5 accepts";
        if (!ok) ulog("web request failed: %s | %s", error.c_str(), failureDetail(fail).c_str());
        else ulog("web request done: %u bytes", (unsigned)body.size());
    } catch (...) {
        ok = false;
        body.clear();
        error = "The request stopped after an internal error";
    }
    if (!ok) body.clear();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.received = keepReceived;
        g_status.total = keepTotal;
    }
    g_busy.store(false);
    return ok;
}

} // namespace updater
} // namespace as5
