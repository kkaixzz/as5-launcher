#pragma once
// AS5 controller input: d-pad and left stick with a dead zone and key repeat,
// confirm/back mapping (swappable), vibration and light bar.
#include <stdint.h>
#include <string>

namespace input {

enum : uint32_t {
    UP = 1u << 0, DOWN = 1u << 1, LEFT = 1u << 2, RIGHT = 1u << 3,
    CONFIRM = 1u << 4, BACK = 1u << 5, L1 = 1u << 6, R1 = 1u << 7,
    OPTIONS = 1u << 8, TRIANGLE = 1u << 9, SQUARE = 1u << 10,
    L2 = 1u << 11, R2 = 1u << 12, L3 = 1u << 13, R3 = 1u << 14, TOUCH = 1u << 15,
};

struct Config {
    bool swap = false;     // swap Confirm and Back
    int deadzone = 25;     // percent of stick travel
    int delayMs = 380;     // first repeat
    int rateMs = 90;       // following repeats
    bool vibration = true;
};

void init(int32_t userId);
void configure(const Config& c);
void poll(double now);
bool pressed(uint32_t b);   // went down this frame (directions include auto-repeat)
bool held(uint32_t b);
bool anyPressed();
void swallow();             // forget this frame's presses (after a screen change)
uint32_t rawButtons();      // hardware bitmask, for the button test
int stickX(); int stickY(); int rstickX(); int rstickY(); int l2(); int r2();
bool connected();
bool vibrate(int strength, double seconds);  // false when off or unsupported
void setLightBar(uint32_t rgb);
std::string controllerInfo();
const char* confirmName();
const char* backName();

} // namespace input
