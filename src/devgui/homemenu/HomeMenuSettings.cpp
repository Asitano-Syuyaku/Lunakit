#include "devgui/homemenu/HomeMenuSettings.h"

#include "devgui/DevGuiManager.h"
#include "devgui/savedata/DevGuiSaveData.h"
#include "devgui/settings/DevGuiSettings.h"
#include "imgui.h"

HomeMenuSettings::HomeMenuSettings(DevGuiManager* parent, const char* menuName, bool isDisplayInListByDefault)
    : HomeMenuBase(parent, menuName, isDisplayInListByDefault) {}

void HomeMenuSettings::updateMenuDisplay() {
    DevGuiSettings* set = mParent->getSettings();

    ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);

    for (int i = 0; i < set->getTotalSettings(); i++) {
        DevGuiSettingsEntry* entry = set->getSettingEntry(i);
        parameterEdit(entry->getName(), entry->getValuePtr(), entry->isAllowSave());
    }

    if (ImGui::BeginMenu("Fall Rescue")) {
        using Place = DevGuiSettings::RescuePlace;
        auto place = [&](const char* label, Place value) {
            if (ImGui::MenuItem(label, nullptr, set->rescuePlace == value)) {
                set->rescuePlace = value;
                mParent->getSaveData()->queueSaveWrite();
            }
        };
        ImGui::TextDisabled("Destination");
        place("Off", Place::Off);
        place("TP Slot", Place::Slot);
        place("Scene Start", Place::Entry);
        place("Last Ground", Place::Ground);
        ImGui::Separator();
        parameterEdit("Reload Scene", &set->rescueReload, true);
        ImGui::EndMenu();
    }
    ImGui::PopItemFlag();
}

void HomeMenuSettings::parameterEdit(const char* name, bool* value, bool isSave) {
    if (ImGui::MenuItem(name, NULL, *value)) {
        *value = !(*value);
        if (isSave)
            mParent->getSaveData()->queueSaveWrite();
    }
}
