// Where the player is and how far they have got, for the guide panel. Reads only; changes nothing in the game.
#ifndef GUIDE_STATE_H
#define GUIDE_STATE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t scene;          // SCENE_*
    int32_t isAdult;        // 0 or 1
    int32_t isMasterQuest;  // 0 or 1, for this scene
    uint32_t questItems;    // gSaveContext.inventory.questItems
    int32_t hasIronBoots;   // 0 or 1
    int32_t hasLens;        // 0 or 1
} GuideState;

// Returns 0, leaving state alone, when no file is being played (the title, the file select).
int GuideState_Read(GuideState* state);

#ifdef __cplusplus
}
#endif

#endif
