#pragma once

#include "al/Library/Nerve/Nerve.h"

#include "info/InfoProviderActor.h"

class InfoProviderGrowPlantSeed : public InfoProviderActor {
public:
    static constexpr const char* cClassName = "13GrowPlantSeed";

    InfoProviderGrowPlantSeed(Key* actor);

protected:
    void displayImpl() override;

private:
    const al::Nerve* mWaitNerve = nullptr;
    const al::Nerve* mWaitWaterNerve = nullptr;
};
