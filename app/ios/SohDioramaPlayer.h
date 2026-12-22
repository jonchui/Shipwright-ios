// SohDioramaPlayer.h -- the player's side of the diorama: where they sit, the
// board in front of them, and the pinches that move it.
//
// Shared by the headset's loop and the simulator's preview, and tested on the
// Mac (tests/diorama/SohDioramaTest.c).
#pragma once

#include "SohDiorama.h"
#include "SohDioramaHands.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SohDioramaPinch {
    int pinchId; // 0 when free
    SohVector3 point;
} SohDioramaPinch;

typedef struct SohDioramaPlayer {
    int hasSeat;
    SohVector3 seatEyes; // where the player was when the board was asked for
    float seatHeading;
    SohDioramaBoard board;
    SohDioramaGrab grab;
    SohDioramaPinch steadyPinches[2];
    SohDioramaCarry carry; // Link, in a hand
    float viewWidth;    // SohDiorama_ViewWidth when last looked at; 0 before the board is placed
    float widthTarget;  // the width it is gliding to since that changed, metres; 0 when it is there
} SohDioramaPlayer;

// Puts the board back in front of the player, at its first size. From any thread.
void SohDiorama_Reset(void);

// The next zoom: close, wide, far, the whole map, and round again. From any thread.
void SohDiorama_StepZoom(void);

// A pinch that is held, at a point in the room (metres), and its end. From any
// thread; ids start at 1 and a third pinch at once is ignored.
void SohDiorama_PinchMoved(int pinchId, float x, float y, float z);
void SohDiorama_PinchEnded(int pinchId);

// Forgets pinches, hands and resets left over from an earlier session.
void SohDiorama_ForgetPinches(void);

// One frame: takes a seat if needed, follows Link and obeys the pinches. One that
// begins at Link carries him; any other moves the board.
void SohDiorama_StepPlayer(SohDioramaPlayer* player, const SohDioramaArea* area, SohVector3 eyes, float lookHeading,
                           float seconds);

#ifdef __cplusplus
}
#endif
