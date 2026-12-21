#pragma once
#include <string>

namespace ftpbridge {
// The bridge is read-only. It downloads only the PS4 title database to AS5's
// own data folder; it never uploads or changes console files.
std::string host();
bool saveHost(const std::string& value, std::string& error);
bool downloadAppDb(std::string& detail);
}
