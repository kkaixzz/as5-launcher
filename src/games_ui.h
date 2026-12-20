#pragma once
// AS5 "My games" screens (screen_games.cpp): the library grid, game details,
// Add / Edit game, artwork and RAWG search. Drawn inside the Home screen, so
// the Control Center and transitions behave exactly as on Home.
// The RAWG rows for Settings > Network are in rawg_settings.cpp.
#include <stddef.h>
#include <string>
#include <vector>
#include <functional>
#include "ui.h"

namespace as5 {

bool gamesUiActive();
void gamesUiOpen();
void gamesUiClose();
void gamesUiFrame(bool input);

void rawgSettingsRows(std::vector<ui::Row>& rows);

// On-screen keyboard that shows * for every character (overlays.cpp), for the
// RAWG API key. The typed text is cleared from the keyboard when it closes.
void oskOpenMasked(const std::string& title, size_t maxLen, std::function<void(bool, const std::string&)> done);

} // namespace as5
