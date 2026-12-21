#pragma once
#include <string>

namespace ftpbridge {
// The bridge is read-only. It downloads only the PS4 title database to AS5's
// own data folder; it never uploads or changes console files.
std::string host();
bool saveHost(const std::string& value, std::string& error);
bool downloadAppDb(std::string& detail);
// Explicit, read-only FTP folder listing that writes games.json into AS5 storage.
bool exportUserAppsJson(std::string& detail);
// Run the blocking FTP export away from the UI thread.
bool startExportUserAppsJson(std::string& error);
bool exportBusy();
bool takeExportResult(bool& ok, std::string& detail);
}
