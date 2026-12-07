// Virtual Xbox controllers, so the game can be played without a physical device.
#pragma once

namespace pad {
constexpr int playerCount = 2;

struct Input {
    unsigned short buttons;                       // XINPUT_GAMEPAD_* bits
    unsigned char leftTrigger, rightTrigger;
    short leftX, leftY, rightX, rightY;
};

// Redirects the game's XInput imports. Call once, on the game thread.
bool Install();
// Holds the input for the given time, then returns to neutral on its own.
// The controller of a player appears with its first input. The game needs a moment to
// notice it, so that input starts later. Returns this delay in milliseconds.
unsigned Hold(int player, const Input& input, unsigned milliseconds);
void ReleaseAll();
}
