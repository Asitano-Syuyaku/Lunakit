#pragma once

#include "game/System/PlayerHitPointData.h"

#include "devgui/categories/CategoryBase.h"

class CategoryHealth : public CategoryBase {
public:
    CategoryHealth(const char* catName, const char* catDesc, sead::Heap* heap);

    void updateCat() override;
    void updateCatDisplay() override;

    void setHealth(PlayerHitPointData* data, int health, bool kidsMode);

protected:
    PlayerHitPointData* mHitData;
    bool mIsOverride = false;
    bool mIsKidsMode = false;
    bool mIsExtendSlider = false;

    bool mIsKillPlayer = false;
    int mTargetHealth = 3;
};
