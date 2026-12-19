#pragma once

#include "devgui/windows/WindowBase.h"
#include "helpers/Utf8.h"

__attribute__((used)) static const char* windowNameMoonRefresh = "Moon Refresh";

class WindowMoonRefresh : public WindowBase {
public:
    WindowMoonRefresh(DevGuiManager* parent, const char* winName, bool isActiveByDefault);

    bool tryUpdateWinDisplay() override;

    void setMoonOptions(bool gray, bool disableSaving);
    bool getIsGrayRefreshEnabled() { return mIsGrayRefreshEnabled; };

    bool getIsRefreshEnabled() { return mIsRefreshEnabled; };

    const char* getRefreshText() const { return mRefreshText; }

    // Preserve the original 24-byte game-string patch; Japanese uses 3 bytes per character.
    static constexpr int MaxCharacters = 23;

    void setIsGrayRefreshEnabled(bool enabled) { mIsGrayRefreshEnabled = enabled; };

    void setIsRefreshEnabled(bool enabled) { mIsRefreshEnabled = enabled; };

    void setRefreshText(const char* text) { Utf8::copy(mRefreshText, sizeof(mRefreshText), text, MaxCharacters); }

private:
    bool mIsGrayRefreshEnabled = false;
    bool mIsRefreshEnabled = false;
    char mRefreshText[MaxCharacters + 1] = {"///////////////////////"};

    const char* mKeyboardText = nullptr;
    bool mIsKeyboardInUse = false;
    bool mWasKeyboardOpen = false;
    bool mKeyboardFailed = false;
    bool mKeyboardTextTooLong = false;
};
