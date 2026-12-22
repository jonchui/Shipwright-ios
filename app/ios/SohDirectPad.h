// SohDirectPad.h — an ordinary gamepad (DualShock 4, DualSense, Xbox...) as the N64 controller.
//
// The layout is Mario64MR's (visionos/Mario64MR/GamePad.swift), which is known to work on the headset:
// A = A, X / B = B, left trigger = Z, right trigger or bumper = R, left bumper = L, right stick = C, menu = Start.
// On a DualShock 4: Cross = A, Square / Circle = B, L2 = Z, R2 / R1 = R, L1 = L, Options = Start.
//
// Pure functions only, so tests/direct_pad_test.c can check them on a Mac.
#ifndef SOH_DIRECT_PAD_H
#define SOH_DIRECT_PAD_H

#include <math.h>
#include <stdbool.h>

// N64 button bits (libultraship's controller.h).
enum {
    SOH_N64_A = 0x8000,
    SOH_N64_B = 0x4000,
    SOH_N64_Z = 0x2000,
    SOH_N64_START = 0x1000,
    SOH_N64_DPAD_UP = 0x0800,
    SOH_N64_DPAD_DOWN = 0x0400,
    SOH_N64_DPAD_LEFT = 0x0200,
    SOH_N64_DPAD_RIGHT = 0x0100,
    SOH_N64_L = 0x0020,
    SOH_N64_R = 0x0010,
    SOH_N64_C_UP = 0x0008,
    SOH_N64_C_DOWN = 0x0004,
    SOH_N64_C_LEFT = 0x0002,
    SOH_N64_C_RIGHT = 0x0001,
};

// The stick range the engine produces for its own gamepads.
#define SOH_N64_STICK_RANGE 85.0f
#define SOH_C_STICK_THRESHOLD 0.5f

// What the gamepad reports. Sticks run from -1 to 1, right and up positive.
typedef struct {
    bool a, b, x, menu;
    bool leftTrigger, rightTrigger, leftBumper, rightBumper;
    bool dpadUp, dpadDown, dpadLeft, dpadRight;
    float leftX, leftY, rightX, rightY;
} SohGamepadReading;

/// The N64 buttons a gamepad reading holds down.
static inline unsigned int SohDirectPad_Buttons(const SohGamepadReading* reading) {
    unsigned int buttons = 0;
    if (reading->a) buttons |= SOH_N64_A;
    if (reading->b || reading->x) buttons |= SOH_N64_B;
    if (reading->leftTrigger) buttons |= SOH_N64_Z;
    if (reading->rightTrigger || reading->rightBumper) buttons |= SOH_N64_R;
    if (reading->leftBumper) buttons |= SOH_N64_L;
    if (reading->menu) buttons |= SOH_N64_START;
    if (reading->dpadUp) buttons |= SOH_N64_DPAD_UP;
    if (reading->dpadDown) buttons |= SOH_N64_DPAD_DOWN;
    if (reading->dpadLeft) buttons |= SOH_N64_DPAD_LEFT;
    if (reading->dpadRight) buttons |= SOH_N64_DPAD_RIGHT;
    if (reading->rightY > SOH_C_STICK_THRESHOLD) buttons |= SOH_N64_C_UP;
    if (reading->rightY < -SOH_C_STICK_THRESHOLD) buttons |= SOH_N64_C_DOWN;
    if (reading->rightX < -SOH_C_STICK_THRESHOLD) buttons |= SOH_N64_C_LEFT;
    if (reading->rightX > SOH_C_STICK_THRESHOLD) buttons |= SOH_N64_C_RIGHT;
    return buttons;
}

/// One stick axis (-1 to 1) in the N64's range.
static inline signed char SohDirectPad_Axis(float value) {
    return (signed char)lroundf(fmaxf(-1.0f, fminf(1.0f, value)) * SOH_N64_STICK_RANGE);
}

/// Replaces a stick position with the gamepad's when the gamepad's is pushed further.
static inline void SohDirectPad_MergeStick(float x, float y, signed char* stickX, signed char* stickY) {
    int newX = SohDirectPad_Axis(x), newY = SohDirectPad_Axis(y);
    int newLength = newX * newX + newY * newY;
    int oldLength = *stickX * *stickX + *stickY * *stickY;
    if (newLength > oldLength) {
        *stickX = (signed char)newX;
        *stickY = (signed char)newY;
    }
}

#endif
