#pragma once
// Everything that talks to PS4 system services lives here, so the parts
// that need a jailbroken console with homebrew access are in one place.
#include <stdint.h>
#include <string>

namespace platform {

int launchTitle(const std::string& titleId, int32_t userId);   // < 0 = error code
std::string userName(int32_t userId);
void clockParams(bool& h24, int& tzMin, int& dst);
std::string clockText(bool h24, int tzMin, int dst);
std::string dateText(int tzMin, int dst);
const char* nativeNote();

} // namespace platform
