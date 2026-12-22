// SohVRPad.h — what an ordinary gamepad and the PS VR2 Sense pair do in first-person VR.
//
// A gamepad's right stick stays the four yellow C buttons, as outside VR, and its D-pad turns the player.
// A Sense pair has no D-pad and reaches its C items through the item wheel, so its right stick turns.
//
// Pure functions only, so tests/vr_pad_test.c can check them on a Mac.
#ifndef SOH_VR_PAD_H
#define SOH_VR_PAD_H

// N64 button bits (libultraship's controller.h).
enum {
    SOH_VR_PAD_TURN_LEFT = 0x0200,  // D-pad left
    SOH_VR_PAD_TURN_RIGHT = 0x0100, // D-pad right
};

// A Sense stick inside this range is at rest (the same value as overlay 0047).
#define SOH_VR_SENSE_REST 0.02f
// How far a Sense stick is pushed for a full-speed turn.
#define SOH_VR_SENSE_FULL_TURN 0.67f

/// How fast to turn, from -1 (left) to 1 (right). A Sense stick that is pushed wins over the D-pad.
static inline float SohVRPad_TurnAxis(float senseStickX, unsigned int heldButtons) {
    if (senseStickX > SOH_VR_SENSE_REST || senseStickX < -SOH_VR_SENSE_REST) {
        const float turn = senseStickX / SOH_VR_SENSE_FULL_TURN;
        if (turn > 1.0f) return 1.0f;
        if (turn < -1.0f) return -1.0f;
        return turn;
    }
    float turn = 0.0f;
    if (heldButtons & SOH_VR_PAD_TURN_RIGHT) turn += 1.0f;
    if (heldButtons & SOH_VR_PAD_TURN_LEFT) turn -= 1.0f;
    return turn;
}

/// The buttons the game sees: all of them, C buttons included, except the two that turn.
static inline unsigned short SohVRPad_GameButtons(unsigned int buttons) {
    return (unsigned short)(buttons & ~(unsigned int)(SOH_VR_PAD_TURN_LEFT | SOH_VR_PAD_TURN_RIGHT));
}

#endif
