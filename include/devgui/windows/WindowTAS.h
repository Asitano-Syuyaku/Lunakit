#pragma once

#include "devgui/windows/WindowBase.h"
#include "helpers/FileMonitor.h"

__attribute__((used)) static const char* windowNameTas = "TAS";

class WindowTAS : public WindowBase {
public:
    WindowTAS(DevGuiManager* parent, const char* winName, bool isActiveByDefault);

    // Called once per ImGui frame, including while the menu is closed.
    void updateFilesAndDrawNotification();
    void requestRefresh(bool mailbox = false);
    bool refreshPending() const { return mMailboxPending != 0; }
    bool refreshFailed() const { return mRefreshFailed; }
    bool tryUpdateWinDisplay() override;

private:
    FileMonitor mScriptMonitor;
    FileMonitor mReplayMonitor;
    unsigned mMailboxPending = 0;
    bool mRefreshFailed = false;
    bool mDetectFileChanges = true;
    unsigned mNextMonitor = 0;
    bool mRefreshNeeded[2] = {};
    bool mNotifyAfterRefresh[2] = {};
    double mNextRefresh[2] = {};
    double mNotifyUntil = 0;
    unsigned mNotification = 0;
    bool isStartTAS = false;
    bool isStartRecord = false;
    bool isStartReplay = false;
};
