#pragma once

#include "devgui/windows/WindowBase.h"

__attribute__((used)) static const char* windowNameFallRescue = "Fall Rescue";

class WindowFallRescue : public WindowBase {
public:
    WindowFallRescue(DevGuiManager* parent, const char* winName, bool isActiveByDefault);

    bool tryUpdateWinDisplay() override;
};
