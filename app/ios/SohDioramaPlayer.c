// SohDioramaPlayer.c -- see SohDioramaPlayer.h.
#include "SohDioramaPlayer.h"

#include <math.h>
#include <os/lock.h>
#include <string.h>

static os_unfair_lock sLock = OS_UNFAIR_LOCK_INIT;
static SohDioramaPinch sPinches[2];
static int sResetRequested;

static const float kZoomSeconds = 0.18f; // to close about two thirds of a change of width, as the region does
static const float kWidthReached = 0.002f; // metres

void SohDiorama_Reset(void) {
    os_unfair_lock_lock(&sLock);
    sResetRequested = 1;
    os_unfair_lock_unlock(&sLock);
}

void SohDiorama_StepZoom(void) {
    os_unfair_lock_lock(&sLock);
    SohDiorama_SetZoom((SohDioramaZoom)((gSohDioramaZoom + 1) % SOH_DIORAMA_ZOOM_COUNT));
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
    SohDiorama_ForgetHands();
}

static void TakeSeat(SohDioramaPlayer* player, SohVector3 eyes, float lookHeading) {
    SohDiorama_LetGoOfLink(&player->carry);
    memset(player, 0, sizeof(*player));
    player->hasSeat = 1;
    player->seatEyes = eyes;
    player->seatHeading = lookHeading;
    // For the panel, until there is an area to place.
    player->board.placement = SohDiorama_InitialPlacement(eyes, lookHeading, 0.0f);
}

// Sizes the board for what it shows: at once when it is new, else gliding, and in
// proportion to the size the player has given it.
static void StepZoomWidth(SohDioramaPlayer* player, float seconds) {
    if (!player->board.placed) {
        return;
    }
    SohDioramaPlacement* placement = &player->board.placement;
    float viewWidth = SohDiorama_ViewWidth((SohDioramaZoom)gSohDioramaZoom, player->board.region);
    if (player->viewWidth <= 0.0f) {
        *placement = SohDiorama_ResizeBoard(*placement, player->seatEyes, viewWidth);
    } else if (viewWidth != player->viewWidth) {
        float from = player->widthTarget > 0.0f ? player->widthTarget : placement->width;
        player->widthTarget = from * viewWidth / player->viewWidth;
    }
    player->viewWidth = viewWidth;
    if (player->widthTarget <= 0.0f) {
        return;
    }
    float before = placement->width;
    float width = before + (player->widthTarget - before) * (1.0f - expf(-seconds / kZoomSeconds));
    *placement = SohDiorama_ResizeBoard(*placement, player->seatEyes, width);
    int isThere = fabsf(player->widthTarget - placement->width) < kWidthReached;
    int isAtLimit = seconds > 0.0f && placement->width == before;
    if (isThere || isAtLimit) {
        player->widthTarget = 0.0f;
    }
}

// Takes Link with a pinch that has just begun at him, holds him, or lets go of him
// when his pinch has ended. `begun` tells which pinches are new.
static void StepCarry(SohDioramaPlayer* player, const SohDioramaArea* area, const SohDioramaPinch pinches[2],
                      const int begun[2], float seconds) {
    SohDioramaCarry* carry = &player->carry;
    int isPinched = 0;
    for (int index = 0; index < 2; index++) {
        if (pinches[index].pinchId == 0) {
            continue;
        }
        SohVector3 point = SohDiorama_PinchPoint(pinches[index].point);
        if (begun[index]) {
            SohDiorama_PickUpLink(carry, &player->board, area, pinches[index].pinchId, point);
        }
        if (pinches[index].pinchId == carry->pinchId) {
            isPinched = 1;
            SohDiorama_HoldLink(carry, &player->board, point, seconds);
        }
    }
    if (carry->pinchId != 0 && !isPinched) {
        SohDiorama_LetGoOfLink(carry);
    }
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
    // The board follows Link, but not while he is in a hand: it would run away from it.
    int isCarrying = player->carry.pinchId != 0 && SohDiorama_IsLinkHeld();
    const SohDioramaArea* shown = isCarrying ? &player->carry.area : area;
    SohDiorama_UpdateBoard(&player->board, shown, player->seatEyes, player->seatHeading, seconds);

    int begun[2];
    for (int index = 0; index < 2; index++) {
        begun[index] = pinches[index].pinchId != 0 && pinches[index].pinchId != player->steadyPinches[index].pinchId;
    }
    StepCarry(player, area, pinches, begun, seconds);

    int handCount = 0, handIds[2] = { 0, 0 };
    SohVector3 points[2] = { { 0 } };
    for (int index = 0; index < 2; index++) {
        SohDioramaPinch* steady = &player->steadyPinches[index];
        if (pinches[index].pinchId != 0 && pinches[index].pinchId == steady->pinchId) {
            pinches[index].point = SohDiorama_SteadyPoint(steady->point, pinches[index].point, seconds);
        }
        *steady = pinches[index];
        if (steady->pinchId != 0 && steady->pinchId != player->carry.pinchId) {
            handIds[handCount] = steady->pinchId;
            points[handCount] = steady->point;
            handCount++;
        }
    }
    if (handCount > 0) {
        player->widthTarget = 0.0f; // the hands size it now
    }
    StepZoomWidth(player, seconds);
    player->board.placement =
        SohDiorama_UpdateGrab(&player->grab, player->board.placement, handCount, handIds, points);
    SohDiorama_PublishFingertips(&player->board);
}
