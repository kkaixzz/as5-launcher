#pragma once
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
};

Status getStatus();
bool checkAsync();
bool downloadAsync();

} // namespace updater
} // namespace as5
