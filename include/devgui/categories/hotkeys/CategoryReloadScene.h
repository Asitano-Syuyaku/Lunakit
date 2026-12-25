#pragma once

#include "sead/math/seadQuat.h"

#include "devgui/categories/hotkeys/CategoryHotkeyBase.h"

class GameDataFile;
class StageScene;

class CategoryReloadScene : public CategoryHotkeyBase {
public:
    struct StageInitSnapshot {
        GameDataFile* file = nullptr;
        int shopStatus = 0;
        bool isWarpCheckpoint = false;
        bool isMissRestart = false;
        bool valid = false;
        char startId[128]{};
        char checkpoint[128]{};
    };

    CategoryReloadScene(const char* catName, const char* catDesc, sead::Heap* heap);
    void updateCat() override;
    void updateCatDisplay() override;

    void hotkeyFunc() override;
    bool tryReload();
    static bool tryReloadAtEntrance(StageScene* scene);
    // Reloads for TAS rewind/restart without clearing Checkpoint::SceneEntry state
    // (mShopStatus, start ID). Optionally stops stray "Shop" BGM if the original scene
    // entry did not have Shop BGM playing.
    static bool tryReloadAtEntranceForTas(StageScene* scene, bool stopShopBgm = false);

    static StageInitSnapshot captureStageInit();
    static void recordStageEntrance(StageScene* scene, const StageInitSnapshot& snap);

private:
    bool mIsLoadPos = false;

    sead::Vector3f reloadStageTrans = sead::Vector3f::zero;
    sead::Quatf reloadStageQuat = sead::Quatf::unit;
    int reloadStageForPos = -1;
};
