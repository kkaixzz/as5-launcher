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

} // namespace updater
} // namespace as5
