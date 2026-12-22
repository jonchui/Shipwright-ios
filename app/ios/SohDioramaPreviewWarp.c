// SohDioramaPreviewWarp.c -- lets the simulator's preview visit another area.
//
// Only in simulator builds with the remote console; nothing of it is in the app
// for the headset.
#include <TargetConditionals.h>

#if TARGET_OS_SIMULATOR && defined(SOH_REMOTE_CONSOLE) && SOH_REMOTE_CONSOLE
#include "global.h"

extern PlayState* gPlayState;

// Leaves for `entrance`, like the engine's own debug console command. Zero when
// no area is being played.
int SohDioramaPreview_Warp(int entrance) {
    if (gPlayState == NULL) {
        return 0;
    }
    gPlayState->nextEntranceIndex = entrance;
    gPlayState->transitionTrigger = TRANS_TRIGGER_START;
    gPlayState->transitionType = TRANS_TYPE_INSTANT;
    gSaveContext.nextTransitionType = TRANS_TYPE_INSTANT;
    return 1;
}

// Drops a green rupee beside Link, as far along x as `offset`.
int SohDioramaPreview_DropRupee(float offset) {
    if (gPlayState == NULL) {
        return 0;
    }
    Vec3f position = GET_PLAYER(gPlayState)->actor.world.pos;
    position.x += offset;
    position.y += 10.0f;
    return Item_DropCollectible(gPlayState, &position, ITEM00_RUPEE_GREEN) != NULL;
}

// The rupees Link has, with those still being counted.
int SohDioramaPreview_CountRupees(void) {
    return gSaveContext.rupees + gSaveContext.rupeeAccumulator;
}

void SohDioramaPreview_SetRupees(int rupees) {
    gSaveContext.rupees = rupees;
}

// Where the newest item lying around is. Zero when there is none.
int SohDioramaPreview_FindItem(float position[3]) {
    if (gPlayState == NULL) {
        return 0;
    }
    for (Actor* actor = gPlayState->actorCtx.actorLists[ACTORCAT_MISC].head; actor != NULL; actor = actor->next) {
        if (actor->id == ACTOR_EN_ITEM00) {
            position[0] = actor->world.pos.x;
            position[1] = actor->world.pos.y;
            position[2] = actor->world.pos.z;
            return 1;
        }
    }
    return 0;
}

int SohDioramaPreview_Health(void) {
    return gSaveContext.health;
}

// The actors drawn in the last tick, out of all there are.
void SohDioramaPreview_CountActors(int* drawn, int* total) {
    *drawn = *total = 0;
    if (gPlayState == NULL) {
        return;
    }
    for (int category = 0; category < ACTORCAT_MAX; category++) {
        for (Actor* actor = gPlayState->actorCtx.actorLists[category].head; actor != NULL; actor = actor->next) {
            *total += 1;
            *drawn += actor->isDrawn ? 1 : 0;
        }
    }
}
#endif
