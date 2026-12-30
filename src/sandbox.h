#pragma once
// A PS4 app normally sees only its own folder. The folders that say what is
// installed (/user/app, /user/appmeta, /system_data) are outside of it. GoldHEN
// offers homebrew a call that opens them; this file is the only place using it.
// Read access for the installed list is all AS5 needs it for.
#include <string>

namespace sandbox {

// Asks GoldHEN for access. Call once, from the main thread, before anything
// reads the console's folders. False when it did not work: AS5 still runs, but
// can't list installed titles and says so.
bool leave();

bool outside();              // true once /user/app can be listed
const std::string& note();   // what happened, for the detection report

// Path of a file inside AS5's own package, e.g. "assets/fonts/Bold.ttf".
// The app0 folder stops working after leave(), so ask each time instead of keeping it.
std::string appFile(const std::string& relative);

} // namespace sandbox
