// Checks the gamepad's jobs in VR. Run: clang -Wall -Werror tests/vr_pad_test.c -o /tmp/vr_pad_test && /tmp/vr_pad_test
#include "../app/ios/SohDirectPad.h"
#include "../app/ios/SohVRPad.h"

#include <stdio.h>

typedef struct {
    const char* name;
    SohGamepadReading reading;
    float senseStickX;
    unsigned int gameButtons;
    float turn;
} VRPadCase;

static const VRPadCase CASES[] = {
    { "nothing held", { 0 }, 0.0f, 0, 0.0f },
    { "right stick up is C up", { .rightY = 0.9f }, 0.0f, SOH_N64_C_UP, 0.0f },
    { "right stick down is C down", { .rightY = -0.9f }, 0.0f, SOH_N64_C_DOWN, 0.0f },
    { "right stick left is C left and does not turn", { .rightX = -0.9f }, 0.0f, SOH_N64_C_LEFT, 0.0f },
    { "right stick right is C right and does not turn", { .rightX = 0.9f }, 0.0f, SOH_N64_C_RIGHT, 0.0f },
    { "d-pad left only turns", { .dpadLeft = true }, 0.0f, 0, -1.0f },
    { "d-pad right only turns", { .dpadRight = true }, 0.0f, 0, 1.0f },
    { "d-pad up is untouched", { .dpadUp = true }, 0.0f, SOH_N64_DPAD_UP, 0.0f },
    { "turn while using an item", { .dpadLeft = true, .rightX = 0.9f }, 0.0f, SOH_N64_C_RIGHT, -1.0f },
    { "other buttons pass", { .a = true, .leftTrigger = true }, 0.0f, SOH_N64_A | SOH_N64_Z, 0.0f },
    { "Sense stick turns fully", { 0 }, 1.0f, 0, 1.0f },
    { "Sense stick turns fully left", { 0 }, -1.0f, 0, -1.0f },
    { "Sense stick half way", { 0 }, 0.335f, 0, 0.5f },
    { "Sense stick at rest", { 0 }, 0.01f, 0, 0.0f },
};

int main(void) {
    int failures = 0;
    const int caseCount = sizeof(CASES) / sizeof(CASES[0]);
    for (int i = 0; i < caseCount; i++) {
        const unsigned int held = SohDirectPad_Buttons(&CASES[i].reading);
        const unsigned int gameButtons = SohVRPad_GameButtons(held);
        const float turn = SohVRPad_TurnAxis(CASES[i].senseStickX, held);
        if (gameButtons != CASES[i].gameButtons || fabsf(turn - CASES[i].turn) > 0.001f) {
            printf("FAIL %s: buttons %04x turn %.2f\n", CASES[i].name, gameButtons, turn);
            failures++;
        }
    }
    printf("VR pad: %d checks, %d failed\n", caseCount, failures);
    return failures != 0;
}
