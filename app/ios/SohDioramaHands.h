// SohDioramaHands.h -- your hands on the diorama: fingertips that collect what
// they touch, and a pinch that picks Link up.
//
// The headset's loop (or the simulator's preview) reports the hands and steps the
// carry, on its own thread. The game (overlay 0076) reads what is touched and
// where Link is held, and says when he may be. Plain C, tested on the Mac
// (tests/diorama/SohDioramaTest.c).
#pragma once

#include "SohDiorama.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SOH_DIORAMA_HANDS = 2,
    SOH_DIORAMA_THUMB = 0,
    SOH_DIORAMA_INDEX = 1,
    SOH_DIORAMA_FINGERS = 5,
};

// Link in a pinch, from picking him up until the pinch ends.
typedef struct SohDioramaCarry {
    int pinchId;         // 0 when nobody holds him
    SohVector3 point;    // of the pinch, steadied, in the room
    float grip;          // how far above his feet it holds him, game units
    SohDioramaArea area; // when he was picked up: the board stays there meanwhile
} SohDioramaCarry;

// --- The headset's side ------------------------------------------------------

// A tracked hand's fingertips in the room (metres), thumb first; NULL when lost.
void SohDiorama_SetFingertips(int hand, const SohVector3 fingertips[SOH_DIORAMA_FINGERS]);

// Where a pinch reported near `point` holds: between the thumb and index
// fingertips of the tracked hand there, or `point` itself without one.
SohVector3 SohDiorama_PinchPoint(SohVector3 point);

// Picks Link up if a pinch that begins at `point` is at him and the game allows it.
int SohDiorama_PickUpLink(SohDioramaCarry* carry, const SohDioramaBoard* board, const SohDioramaArea* area, int pinchId,
                          SohVector3 point);

// Holds Link under the pinch, on the board.
void SohDiorama_HoldLink(SohDioramaCarry* carry, const SohDioramaBoard* board, SohVector3 point, float seconds);

// The pinch has ended.
void SohDiorama_LetGoOfLink(SohDioramaCarry* carry);

// Non-zero while the game goes along with the carry.
int SohDiorama_IsLinkHeld(void);

// Tells the game where the fingertips are on the board; nowhere without a board.
void SohDiorama_PublishFingertips(const SohDioramaBoard* board);

// Forgets hands and carries left over from an earlier session.
void SohDiorama_ForgetHands(void);

// --- The game's side ---------------------------------------------------------

// Whether Link may be picked up now, and how tall he is.
void SohDiorama_ReportLinkCanBeHeld(int canBeHeld, float height);

// Non-zero while a pinch holds Link; `feet` is where, in the game.
int SohDiorama_HeldLink(SohVector3* feet);

// Takes Link out of the hand for good: a new pinch is needed to hold him again.
void SohDiorama_TakeLinkBack(void);

// Non-zero for an item lying at a point that a fingertip touches.
int SohDiorama_IsTouched(float x, float y, float z);

#ifdef __cplusplus
}
#endif
