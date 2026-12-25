#include "devgui/windows/WindowFallRescue.h"

#include "devgui/DevGuiManager.h"
#include "devgui/savedata/DevGuiSaveData.h"
#include "devgui/settings/DevGuiSettings.h"
#include "imgui.h"

WindowFallRescue::WindowFallRescue(DevGuiManager* parent, const char* winName, bool isActiveByDefault)
    : WindowBase(parent, winName, isActiveByDefault) {}

bool WindowFallRescue::tryUpdateWinDisplay() {
    if (!WindowBase::tryUpdateWinDisplay())
        return false;

    using Place = DevGuiSettings::RescuePlace;
    DevGuiSettings* set = mParent->getSettings();
    bool changed = false;

    ImGui::TextUnformatted("Destination");
    auto place = [&](const char* label, Place value) {
        if (ImGui::RadioButton(label, set->rescuePlace == value) && set->rescuePlace != value) {
            set->rescuePlace = value;
            changed = true;
        }
    };
    place("Off", Place::Off);
    place("TP Slot", Place::Slot);
    place("Scene Start", Place::Entry);
    place("Last Ground", Place::Ground);

    ImGui::Separator();
    changed |= ImGui::Checkbox("Reload Scene", &set->rescueReload);
    changed |= ImGui::Checkbox("Run During TAS", &set->rescueDuringTas);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Off: a TAS dies as it would without Fall Rescue.\n"
                          "On: also rescue while a TAS is playing.\n"
                          "With Reload Scene, the TAS restarts from where it\n"
                          "entered this scene, and repeats if it dies again.");

    if (changed)
        mParent->getSaveData()->queueSaveWrite();
    return true;
}
