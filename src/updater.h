#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>

namespace as5 {
namespace updater {

enum State {
    IDLE, CHECKING, CURRENT, AVAILABLE, DOWNLOADING, DOWNLOADED, FAILED
};

struct Status {
    State state;
    std::string version;
    std::string message;
    std::string packagePath;
    uint64_t received;
    uint64_t total;
    bool hasPackage;
    // After a failure: the failing step, host, HTTP status and SCE error code
    // (every step is also written to /data/AS5/update.log). Empty otherwise.
    std::string detail;
};

Status getStatus();
bool checkAsync();
bool downloadAsync();

// One HTTPS GET into memory, for other AS5 features (the RAWG game database).
// Same network set-up as the updater, TLS verification on. Returns false with a
// readable `error` on failure; `httpCode` is the HTTP status (0 when none came
// back). Refused while an update check or download runs. Logged to
// /data/AS5/update.log without the URL's query string. Blocking: call it from
// a worker thread with a 256 KiB stack, never from the UI thread.
bool fetchHttps(const std::string& url, const char* accept, size_t maxBytes, std::string& body,
                int& httpCode, std::string& error);

} // namespace updater
} // namespace as5
