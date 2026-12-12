#include "info/InfoProviderGrowSeed.h"

#include "hk/ro/RoUtil.h"

#include "game/MapObj/GrowPlantSeed.h"
#include "game/MapObj/GrowSeedStateWait.h"

#include "compat/GameVersion.h"
#include "helpers/NrvHelper.h"
#include "info/InfoProviderActor.h"

InfoProviderGrowPlantSeed::InfoProviderGrowPlantSeed(Key* actor) : InfoProviderActor(actor) {
    // Since 1.2.0 only the active wait state can allow a bounce.
    if (compat::isV130() || hk::ro::getMainModule()->isVersion("120")) {
        mWaitNerve = NrvHelper::getNerveSym<"GrowPlantSeedNrvWait">();
        mWaitWaterNerve = NrvHelper::getNerveSym<"GrowPlantSeedNrvWaitWater">();
    }
}

void InfoProviderGrowPlantSeed::displayImpl() {
    InfoProviderActor::displayImpl();

    auto seed = getKey<GrowPlantSeed>();

    bool canTrample;
    if (mWaitNerve) {
        canTrample = seed->mTrampleCooldown == 0 &&
                     ((al::isNerve(seed, mWaitNerve) && seed->mWait->isConnecting()) ||
                      (al::isNerve(seed, mWaitWaterNerve) && seed->mWaitWater->isConnecting()));
    } else {
        canTrample = seed->mTrampleCooldown == 0 && (seed->mWait->isConnecting() || seed->mWaitWater->isConnecting());
    }

    ImGui::Text("Can Bounce: %s", canTrample ? "True" : "False");
}
