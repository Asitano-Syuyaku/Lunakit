#pragma once

#include "devgui/windows/WindowBase.h"
#include "helpers/FileMonitor.h"

__attribute__((used)) static const char* windowNameTas = "TAS";

class WindowTAS : public WindowBase {
public:
    WindowTAS(DevGuiManager* parent, const char* winName, bool isActiveByDefault);

    // Called once per ImGui frame, including while the menu is closed.
    void updateFilesAndDrawNotification();
    bool tryUpdateWinDisplay() override;

private:
    FileMonitor mScriptMonitor;
    FileMonitor mReplayMonitor;
    u8 mReadBuffer[4096];
    unsigned mMonitorTurn = 0;
    bool mDetectFileChanges = true;
    bool mRefreshNeeded[2] = {};
    bool mNotifyAfterRefresh[2] = {};
    double mNextRefresh[2] = {};
    double mNotifyUntil = 0;
    unsigned mNotification = 0;
    bool isStartTAS = false;
    bool isStartRecord = false;
    bool isStartReplay = false;
};
