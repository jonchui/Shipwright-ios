#include "GuideState.h"

#include "z64.h"
#include "macros.h"
#include "functions.h"
#include "variables.h"
#include "soh/ResourceManagerHelpers.h"

extern PlayState* gPlayState;

int GuideState_Read(GuideState* state) {
    PlayState* play = gPlayState;
    // gPlayState is set only while a file is being played; gameMode can still read TITLE_SCREEN then.
    if (play == NULL) {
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
