// SohDioramaPlayer.c -- see SohDioramaPlayer.h.
#include "SohDioramaPlayer.h"

#include <os/lock.h>
#include <string.h>

static os_unfair_lock sLock = OS_UNFAIR_LOCK_INIT;
static SohDioramaPinch sPinches[2];
static int sResetRequested;

void SohDiorama_Reset(void) {
    os_unfair_lock_lock(&sLock);
    sResetRequested = 1;
    os_unfair_lock_unlock(&sLock);
}

// The slot of `pinchId`, else a free one, else NULL.
static SohDioramaPinch* SlotFor(int pinchId) {
    for (int index = 0; index < 2; index++) {
        if (sPinches[index].pinchId == pinchId) {
            return &sPinches[index];
        }
    }
    for (int index = 0; index < 2; index++) {
        if (sPinches[index].pinchId == 0) {
            return &sPinches[index];
        }
    }
    return NULL;
}

void SohDiorama_PinchMoved(int pinchId, float x, float y, float z) {
    os_unfair_lock_lock(&sLock);
    SohDioramaPinch* slot = SlotFor(pinchId);
    if (slot != NULL) {
        slot->pinchId = pinchId;
        slot->point = (SohVector3){ x, y, z };
    }
    os_unfair_lock_unlock(&sLock);
}

void SohDiorama_PinchEnded(int pinchId) {
    os_unfair_lock_lock(&sLock);
    for (int index = 0; index < 2; index++) {
        if (sPinches[index].pinchId == pinchId) {
            sPinches[index].pinchId = 0;
        }
    }
    os_unfair_lock_unlock(&sLock);
}

void SohDiorama_ForgetPinches(void) {
    os_unfair_lock_lock(&sLock);
    memset(sPinches, 0, sizeof(sPinches));
    sResetRequested = 0;
    os_unfair_lock_unlock(&sLock);
}

static void TakeSeat(SohDioramaPlayer* player, SohVector3 eyes, float lookHeading) {
    memset(player, 0, sizeof(*player));
    player->hasSeat = 1;
    player->seatEyes = eyes;
    player->seatHeading = lookHeading;
    // For the panel, until there is an area to place.
    player->board.placement = SohDiorama_InitialPlacement(eyes, lookHeading, 0.0f);
}

void SohDiorama_StepPlayer(SohDioramaPlayer* player, const SohDioramaArea* area, SohVector3 eyes, float lookHeading,
                           float seconds) {
    SohDioramaPinch pinches[2];
    os_unfair_lock_lock(&sLock);
    int wantsReset = sResetRequested;
    sResetRequested = 0;
    memcpy(pinches, sPinches, sizeof(pinches));
    os_unfair_lock_unlock(&sLock);

    if (wantsReset || !player->hasSeat) {
        TakeSeat(player, eyes, lookHeading);
    }
    SohDiorama_UpdateBoard(&player->board, area, player->seatEyes, player->seatHeading, seconds);

    int handCount = 0, handIds[2] = { 0, 0 };
    SohVector3 points[2] = { { 0 } };
    for (int index = 0; index < 2; index++) {
        SohDioramaPinch* steady = &player->steadyPinches[index];
        if (pinches[index].pinchId != 0 && pinches[index].pinchId == steady->pinchId) {
            pinches[index].point = SohDiorama_SteadyPoint(steady->point, pinches[index].point, seconds);
        }
        *steady = pinches[index];
        if (steady->pinchId != 0) {
            handIds[handCount] = steady->pinchId;
            points[handCount] = steady->point;
            handCount++;
        }
    }
    player->board.placement =
        SohDiorama_UpdateGrab(&player->grab, player->board.placement, handCount, handIds, points);
}
