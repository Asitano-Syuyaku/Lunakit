#pragma once

#include "sead/controller/seadControllerMgr.h"
#include "sead/math/seadVectorFwd.h"

#include "al/Library/Controller/NpadController.h"

#include "devgui/windows/WindowBase.h"
#include "imgui.h"

__attribute__((used)) static const char* windowNameInput = "Input Display";

class WindowInput : public WindowBase {
public:
    WindowInput(DevGuiManager* parent, const char* winName, bool isActiveByDefault);

    void updateWin() override;
    bool tryUpdateWinDisplay() override;

    void drawInputDisplay();
    void drawInputDisplayP2();

    bool isEnabled() { return mIsEnabled; }

    void setEnabled(bool enabled) { mIsEnabled = enabled; }

    bool is2P() { return mIs2P; }

    void set2P(bool is2P) { mIs2P = is2P; }

    ImVec2 getPos() { return mPos; }

    void setPos(const ImVec2& pos) { mPos = pos; }

    ImVec2 getPos2() { return mPos2; }

    void setPos2(const ImVec2& pos) { mPos2 = pos; }

private:
    void drawButton(const ImVec2& pos, bool callback, float radius = 8);
    void drawButtonRect(const ImVec2& pos, bool callback);

public:
    enum ColorSlot { Buttons, Pressed, StickOutline, Background, ColorCount };

    ImVec4 getColor(int slot) const { return mColors[slot]; }

    void setColor(int slot, const ImVec4& color) { mColors[slot] = color; }

private:
    ImVec4 mColors[ColorCount] = {
        {1, 1, 1, 1}, {225.f / 255, 52.f / 255, 235.f / 255, 1}, {128.f / 255, 128.f / 255, 128.f / 255, 1}, {0, 0, 0, 128.f / 255}};

    void drawDisplay(ImVec2 posIn, sead::BitFlag<u32> padHold, sead::Vector2f lStick, sead::Vector2f rStick, const char* player, const char* taser);

    ImVec2 mPos = ImVec2(1000, 500);
    ImVec2 mPos2 = ImVec2(1000, 800);
    bool mIsEnabled = false;
    bool mIs2P = false;

    sead::ControllerMgr* controllerMgr;
    al::NpadController* controller;
    al::NpadController* controller2;
    sead::BitFlag<u32> padHold;
    sead::BitFlag<u32> padHold2;
    sead::Vector2f mLStick;
    sead::Vector2f mRStick;
    sead::Vector2f mLStick2;
    sead::Vector2f mRStick2;
};
