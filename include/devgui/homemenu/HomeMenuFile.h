#pragma once

#include "game/System/GameDataHolder.h"

#include "devgui/homemenu/HomeMenuBase.h"

class StageScene;

enum SaveFileIdx { NONE = -1, FILE1 = 0, FILE2 = 1, FILE3 = 2, FILE4 = 3, FILE5 = 4, MAX_SIZE };

class HomeMenuFile : public HomeMenuBase {
public:
    HomeMenuFile(DevGuiManager* parent, const char* menuName, bool isDisplayInListByDefault);

    void updateMenuDisplay() override;

    static bool isGamePauseMenuOpen(StageScene* scene);
    static bool loadFile(StageScene* scene, GameDataHolder* holder, int index, u32 optionOffset);

private:
    SaveFileIdx selectSaveFile(GameDataHolder* holder, bool isAllowCurrentSave);
};
