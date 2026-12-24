#pragma once

#include "sead/math/seadQuat.h"

#include "game/Player/PlayerActorHakoniwa.h"

#include "devgui/categories/CategoryBase.h"

struct WarpSaveState {
    char stage[128]{};
    bool mSaved = false;
    sead::Vector3f mTrans = sead::Vector3f::zero;
    sead::Quatf mQuat = sead::Quatf::unit;
};

class CategoryWarp : public CategoryBase {
public:
    CategoryWarp(const char* catName, const char* catDesc, sead::Heap* heap);

    void updateCat() override;
    void updateCatDisplay() override;

    void saveTeleportData(PlayerActorHakoniwa* player, int slot);
    void loadTeleportData(PlayerActorHakoniwa* player, int slot);

    const WarpSaveState& selectedSlot() const { return mStates[mCurStateIdx]; }

    static const int mMaxSaves = 8;
private:
    WarpSaveState mStates[mMaxSaves];
    int mCurStateIdx = 0;

    bool mIsUseHotkeys = true;
    bool disablePuppet = false;
};
