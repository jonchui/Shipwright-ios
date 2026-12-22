// Checks the gamepad-to-N64 layout. Run: clang -Wall -Werror tests/direct_pad_test.c -o /tmp/direct_pad_test && /tmp/direct_pad_test
#include "../app/ios/SohDirectPad.h"

#include <stdio.h>

typedef struct {
    const char* name;
    SohGamepadReading reading;
    unsigned int buttons;
} ButtonCase;

static const ButtonCase BUTTON_CASES[] = {
    { "nothing held", { 0 }, 0 },
    { "Cross is A", { .a = true }, SOH_N64_A },
    { "Circle is B", { .b = true }, SOH_N64_B },
    { "Square is B", { .x = true }, SOH_N64_B },
    { "L2 is Z", { .leftTrigger = true }, SOH_N64_Z },
    { "R2 is R", { .rightTrigger = true }, SOH_N64_R },
    { "R1 is R", { .rightBumper = true }, SOH_N64_R },
    { "L1 is L", { .leftBumper = true }, SOH_N64_L },
    { "Options is Start", { .menu = true }, SOH_N64_START },
    { "d-pad up", { .dpadUp = true }, SOH_N64_DPAD_UP },
    { "d-pad down", { .dpadDown = true }, SOH_N64_DPAD_DOWN },
    { "d-pad left", { .dpadLeft = true }, SOH_N64_DPAD_LEFT },
    { "d-pad right", { .dpadRight = true }, SOH_N64_DPAD_RIGHT },
    { "right stick up", { .rightY = 0.9f }, SOH_N64_C_UP },
    { "right stick down", { .rightY = -0.9f }, SOH_N64_C_DOWN },
    { "right stick left", { .rightX = -0.9f }, SOH_N64_C_LEFT },
    { "right stick right", { .rightX = 0.9f }, SOH_N64_C_RIGHT },
    { "right stick barely moved", { .rightX = 0.3f, .rightY = -0.3f }, 0 },
    { "left stick is not a button", { .leftX = 1.0f, .leftY = 1.0f }, 0 },
    { "Z and A together", { .a = true, .leftTrigger = true }, SOH_N64_Z | SOH_N64_A },
};

static int failures = 0;

static void expect(const char* name, int actual, int expected) {
    if (actual != expected) {
        printf("FAIL %s: got %d, expected %d\n", name, actual, expected);
        failures++;
    }
}

int main(void) {
    const int caseCount = sizeof(BUTTON_CASES) / sizeof(BUTTON_CASES[0]);
    for (int i = 0; i < caseCount; i++) {
        expect(BUTTON_CASES[i].name, (int)SohDirectPad_Buttons(&BUTTON_CASES[i].reading), (int)BUTTON_CASES[i].buttons);
    }

    signed char x = 0, y = 0;
    SohDirectPad_MergeStick(1.0f, 0.0f, &x, &y);
    expect("full right", x, 85);
    SohDirectPad_MergeStick(0.0f, 0.0f, &x, &y);
    expect("a resting gamepad leaves the stick alone", x, 85);
    x = y = 0;
    SohDirectPad_MergeStick(0.0f, -2.0f, &x, &y);
    expect("full down, clamped", y, -85);

    printf(failures == 0 ? "direct pad: all passed\n" : "direct pad: %d failed\n", failures);
    return failures != 0;
}
