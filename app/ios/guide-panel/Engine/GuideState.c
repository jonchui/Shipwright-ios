#include "GuideState.h"

#include "z64.h"
#include "macros.h"
#include "functions.h"
#include "variables.h"
#include "soh/ResourceManagerHelpers.h"

extern PlayState* gPlayState;

int GuideState_Read(GuideState* state) {
    PlayState* play = gPlayState;
    // The title screen and file select run demo cutscenes with a PlayState too (they changed the scene
    // and sent both guides off to a dungeon); only real play counts as where the player is.
    if (play == NULL || gSaveContext.gameMode != GAMEMODE_NORMAL) {
        return 0;
    }
    state->scene = play->sceneNum;
    state->isAdult = LINK_IS_ADULT ? 1 : 0;
    state->isMasterQuest = ResourceMgr_IsSceneMasterQuest(play->sceneNum) ? 1 : 0;
    state->questItems = gSaveContext.inventory.questItems;
    state->hasIronBoots = CHECK_OWNED_EQUIP(EQUIP_TYPE_BOOTS, EQUIP_INV_BOOTS_IRON) ? 1 : 0;
    state->hasLens = INV_CONTENT(ITEM_LENS) == ITEM_LENS ? 1 : 0;
    return 1;
}
