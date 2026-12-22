// SohDioramaHands.c -- see SohDioramaHands.h.
#include "SohDioramaHands.h"

#include <math.h>
#include <os/lock.h>
#include <string.h>

static const float kPickUpReach = 0.05f;    // from Link to a pinch that takes him, metres
static const float kTouchReach = 0.02f;     // from an item to a fingertip that touches it, metres
static const float kSameHandReach = 0.15f;  // from the system's pinch to that hand's fingertips, metres
static const float kItemHeight = 30.0f;     // of a rupee above where it lies, game units
static const float kEdgeMargin = 20.0f;     // Link is kept this far inside the board, game units

typedef struct Hand {
    int isTracked;
    SohVector3 fingertips[SOH_DIORAMA_FINGERS];
} Hand;

// Whether the game goes along with the pinch that holds Link.
typedef enum HoldState {
    HOLD_NONE,
    HOLD_LINK,
    HOLD_TAKEN_BACK, // by the game, until the pinch ends
} HoldState;

static os_unfair_lock sLock = OS_UNFAIR_LOCK_INIT;
static Hand sHands[SOH_DIORAMA_HANDS];
static SohVector3 sTouches[SOH_DIORAMA_HANDS * SOH_DIORAMA_FINGERS]; // game units
static int sTouchCount;
static float sTouchRadius; // game units
static HoldState sHoldState;
static SohVector3 sHeldFeet;
static int sLinkCanBeHeld;
static float sLinkHeight = 50.0f;

static float Distance(SohVector3 a, SohVector3 b) {
    return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// From `point` to something standing at `foot`.
static float DistanceToUpright(SohVector3 point, SohVector3 foot, float height) {
    foot.y = fmaxf(foot.y, fminf(foot.y + height, point.y));
    return Distance(point, foot);
}

static float GameUnitsPerMetre(const SohDioramaBoard* board) {
    return 2.0f * fmaxf(board->region.halfX, board->region.halfZ) / board->placement.width;
}

static SohVector3 GamePoint(const SohDioramaBoard* board, SohVector3 point) {
    return SohDiorama_GamePointFromRoom(board->placement, board->region, point);
}

static void SetHoldState(HoldState state) {
    os_unfair_lock_lock(&sLock);
    sHoldState = state;
    os_unfair_lock_unlock(&sLock);
}

// --- The headset's side ------------------------------------------------------

void SohDiorama_SetFingertips(int hand, const SohVector3 fingertips[SOH_DIORAMA_FINGERS]) {
    os_unfair_lock_lock(&sLock);
    sHands[hand].isTracked = fingertips != NULL;
    if (fingertips != NULL) {
        memcpy(sHands[hand].fingertips, fingertips, sizeof(sHands[hand].fingertips));
    }
    os_unfair_lock_unlock(&sLock);
}

SohVector3 SohDiorama_PinchPoint(SohVector3 point) {
    SohVector3 nearest = point;
    float nearestDistance = kSameHandReach;
    os_unfair_lock_lock(&sLock);
    for (int hand = 0; hand < SOH_DIORAMA_HANDS; hand++) {
        SohVector3 thumb = sHands[hand].fingertips[SOH_DIORAMA_THUMB];
        SohVector3 index = sHands[hand].fingertips[SOH_DIORAMA_INDEX];
        SohVector3 middle = { (thumb.x + index.x) * 0.5f, (thumb.y + index.y) * 0.5f, (thumb.z + index.z) * 0.5f };
        float distance = Distance(point, middle);
        if (sHands[hand].isTracked && distance < nearestDistance) {
            nearest = middle;
            nearestDistance = distance;
        }
    }
    os_unfair_lock_unlock(&sLock);
    return nearest;
}

int SohDiorama_PickUpLink(SohDioramaCarry* carry, const SohDioramaBoard* board, const SohDioramaArea* area, int pinchId,
                          SohVector3 point) {
    if (carry->pinchId != 0 || !board->placed || !area->valid) {
        return 0;
    }
    float reach = kPickUpReach * GameUnitsPerMetre(board);
    os_unfair_lock_lock(&sLock);
    SohVector3 pinched = GamePoint(board, point);
    int isTaken = sLinkCanBeHeld && DistanceToUpright(pinched, area->link, sLinkHeight) <= reach;
    float grip = fmaxf(0.0f, fminf(sLinkHeight, pinched.y - area->link.y));
    if (isTaken) {
        sHoldState = HOLD_LINK;
        sHeldFeet = area->link;
    }
    os_unfair_lock_unlock(&sLock);
    if (isTaken) {
        *carry = (SohDioramaCarry){ pinchId, point, grip, *area };
    }
    return isTaken;
}

// `value` between the edges, or in the middle when there is no room between them.
static float Between(float value, float low, float high) {
    return low > high ? (low + high) * 0.5f : fmaxf(low, fminf(high, value));
}

void SohDiorama_HoldLink(SohDioramaCarry* carry, const SohDioramaBoard* board, SohVector3 point, float seconds) {
    const SohDioramaRegion* region = &board->region;
    carry->point = SohDiorama_SteadyPoint(carry->point, point, seconds);
    SohVector3 feet = GamePoint(board, carry->point);
    os_unfair_lock_lock(&sLock);
    float reachX = region->halfX - kEdgeMargin, reachZ = region->halfZ - kEdgeMargin;
    SohVector3 low = { region->center.x - reachX, 0.0f, region->center.z - reachZ };
    SohVector3 high = { region->center.x + reachX, 0.0f, region->center.z + reachZ };
    if (carry->area.measured) { // the game has only his room's floor and doors ready for him
        low.x = fmaxf(low.x, carry->area.roomMin.x);
        low.z = fmaxf(low.z, carry->area.roomMin.z);
        high.x = fminf(high.x, carry->area.roomMax.x);
        high.z = fminf(high.z, carry->area.roomMax.z);
    }
    sHeldFeet.x = Between(feet.x, low.x, high.x);
    sHeldFeet.z = Between(feet.z, low.z, high.z);
    sHeldFeet.y = Between(feet.y - carry->grip, region->center.y, region->center.y + region->height - sLinkHeight);
    os_unfair_lock_unlock(&sLock);
}

void SohDiorama_LetGoOfLink(SohDioramaCarry* carry) {
    carry->pinchId = 0;
    SetHoldState(HOLD_NONE);
}

int SohDiorama_IsLinkHeld(void) {
    os_unfair_lock_lock(&sLock);
    int isHeld = sHoldState == HOLD_LINK;
    os_unfair_lock_unlock(&sLock);
    return isHeld;
}

void SohDiorama_PublishFingertips(const SohDioramaBoard* board) {
    os_unfair_lock_lock(&sLock);
    sTouchCount = 0;
    if (board->placed) {
        sTouchRadius = kTouchReach * GameUnitsPerMetre(board);
        for (int hand = 0; hand < SOH_DIORAMA_HANDS; hand++) {
            for (int finger = 0; sHands[hand].isTracked && finger < SOH_DIORAMA_FINGERS; finger++) {
                sTouches[sTouchCount++] = GamePoint(board, sHands[hand].fingertips[finger]);
            }
        }
    }
    os_unfair_lock_unlock(&sLock);
}

void SohDiorama_ForgetHands(void) {
    os_unfair_lock_lock(&sLock);
    memset(sHands, 0, sizeof(sHands));
    sTouchCount = 0;
    sHoldState = HOLD_NONE;
    os_unfair_lock_unlock(&sLock);
}

// --- The game's side ---------------------------------------------------------

void SohDiorama_ReportLinkCanBeHeld(int canBeHeld, float height) {
    os_unfair_lock_lock(&sLock);
    sLinkCanBeHeld = canBeHeld;
    sLinkHeight = height;
    os_unfair_lock_unlock(&sLock);
}

int SohDiorama_HeldLink(SohVector3* feet) {
    os_unfair_lock_lock(&sLock);
    int isHeld = gSohDioramaMode != 0 && sHoldState == HOLD_LINK;
    if (isHeld) {
        *feet = sHeldFeet;
    }
    os_unfair_lock_unlock(&sLock);
    return isHeld;
}

void SohDiorama_TakeLinkBack(void) {
    os_unfair_lock_lock(&sLock);
    if (sHoldState == HOLD_LINK) {
        sHoldState = HOLD_TAKEN_BACK;
    }
    os_unfair_lock_unlock(&sLock);
}

int SohDiorama_IsTouched(float x, float y, float z) {
    if (gSohDioramaMode == 0) {
        return 0;
    }
    int isTouched = 0;
    os_unfair_lock_lock(&sLock);
    for (int touch = 0; touch < sTouchCount && !isTouched; touch++) {
        isTouched = DistanceToUpright(sTouches[touch], (SohVector3){ x, y, z }, kItemHeight) <= sTouchRadius;
    }
    os_unfair_lock_unlock(&sLock);
    return isTouched;
}
