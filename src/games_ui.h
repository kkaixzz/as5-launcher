#pragma once
// AS5 "My games" screens (screen_games.cpp): the library grid, game details,
// Add / Edit game and artwork. Drawn inside the Home screen, so the Control
// Center and transitions behave exactly as on Home.

namespace as5 {

bool gamesUiActive();
void gamesUiOpen();
void gamesUiClose();
void gamesUiFrame(bool input);

} // namespace as5
