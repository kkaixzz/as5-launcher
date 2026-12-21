#pragma once
// AS5 "My games" service: the signed-in account's own game library
// (library_core.h) and installation checks against the existing game scan.
// Main thread only.
//
// Each AS5 account has its own file, /data/AS5/library/<account id>.lib. A guest
// session gets a library in memory that is never saved. A damaged file that has
// no usable backup is never overwritten.
//
// Installation status is worked out here and never stored. The only
// verification source is AS5's existing game scan (app.db and the title-ID
// folders, see apps.cpp). A game is Installed only when a finished scan (not
// the cached list from the last start) lists its title ID, and only after a
// check has run for it. When the scan found no titles at all, the source is
// treated as unavailable: Installation Unverified, never Not Installed.
// Every check is appended to /data/AS5/detect.log.
#include <string>
#include "library_core.h"

struct AppEntry;

namespace as5 {
namespace mylib {

lib::Library& current();             // loads the account's file on first use and after a switch
bool isGuestLibrary();               // guest: kept in memory only
std::string loadError();             // "" when the last load was fine
bool save(std::string& error);       // atomic write with .bak (library_core); true for a guest
std::string absPath(const std::string& rel);   // "artwork/x.png" -> "/data/AS5/artwork/x.png"

struct Check {
    lib::InstallStatus status = lib::ST_ADDED;
    std::string consoleVersion;   // APP_VER reported by the console (Installed only, may be "")
    std::string source;           // the verification source
    std::string why;              // one or two sentences for the details page
};
Check check(const std::string& titleId);
void verifyAll(const char* reason);          // a check for every entry, logged
void verifyOne(const std::string& titleId);  // a check for one entry, logged
void forget(const std::string& titleId);     // back to Added to Library (new or changed title ID)
void onFrame();                              // runs the checks when a fresh scan arrives
AppEntry* installedEntry(const std::string& titleId);   // the scanned title, only when verified Installed
void logLaunch(const std::string& titleId, const std::string& result);

} // namespace mylib
} // namespace as5
