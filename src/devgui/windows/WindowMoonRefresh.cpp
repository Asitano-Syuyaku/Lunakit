#include "devgui/windows/WindowMoonRefresh.h"

#include "hk/ro/RoUtil.h"

#include <cstring>
#include <memory>

#include "devgui/DevGuiManager.h"
#include "devgui/savedata/DevGuiSaveData.h"
#include "helpers/ModuleExportLookup.h"
#include "helpers/SoftwareKeyboard.h"
#include "imgui.h"
#include "logger/Logger.hpp"

WindowMoonRefresh::WindowMoonRefresh(DevGuiManager* parent, const char* winName, bool isActiveByDefault)
    : WindowBase(parent, winName, isActiveByDefault) {}

void WindowMoonRefresh::setMoonOptions(bool gray, bool disableSaving) {
    if (gray == mIsGrayRefreshEnabled && disableSaving == mIsRefreshEnabled)
        return;
    mIsGrayRefreshEnabled = gray;
    mIsRefreshEnabled = disableSaving;
    mParent->getSaveData()->queueSaveWrite();
}

bool WindowMoonRefresh::tryUpdateWinDisplay() {
    if (!WindowBase::tryUpdateWinDisplay())
        return false;

    bool gray = mIsGrayRefreshEnabled;
    if (ImGui::Checkbox("Reactivate Moons", &gray))
        setMoonOptions(gray, mIsRefreshEnabled);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(
            "If enabled, moons will be reactivated after being collected.\nIf disabled, moons will remain grayed out after being collected.");
    ImGui::SameLine();
    bool disableSaving = mIsRefreshEnabled;
    if (ImGui::Checkbox("Disable Saving Moons", &disableSaving))
        setMoonOptions(mIsGrayRefreshEnabled, disableSaving);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("If enabled, moons will not be saved to the save file.\nIf disabled, moons will be saved to the save file.");

    if (mIsRefreshEnabled) {
        if (ImGui::InputText("Refresh Text", mRefreshText, sizeof(mRefreshText))) {
            setRefreshText(mRefreshText);
            mParent->getSaveData()->queueSaveWrite();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The text displayed when a moon is collected (23 UTF-8 bytes; up to 7 Japanese characters).");
        if (ImGui::Button("Set Text"))
            mWasKeyboardOpen = mParent->tryOpenKeyboard(MaxCharacters, KEYTYPE_QWERTY, &mKeyboardText, &mIsKeyboardInUse);
        ImGui::SameLine();
        if (ImGui::Button("Japanese / System Keyboard")) {
            mKeyboardTextTooLong = false;
            SoftwareKeyboard keyboard;
            if (!keyboard.tryResolve([](const char* name) -> uintptr_t {
                    for (size_t i = 0; i < hk::ro::getNumModules(); ++i) {
                        const auto* module = hk::ro::getModuleByIndex(i);
                        const auto text = module->text(), rodata = module->rodata(), data = module->data();
                        ModuleExportLookup::Module view{{text.start(), text.size()},
                                                        {rodata.start(), rodata.size()},
                                                        {data.start(), data.size()},
                                                        reinterpret_cast<uintptr_t>(module->getNnModule()->m_pDynamicSection)};
                        if (const uintptr_t address = ModuleExportLookup::find(view, name))
                            return address;
                    }
                    return 0;
                })) {
                mKeyboardFailed = true;
                Logger::log("System keyboard unavailable: missing %s\n", keyboard.missingSymbol);
            } else {
                // The system keyboard supplies Japanese kana/kanji conversion and UTF-8 output.
                nn::swkbd::ShowKeyboardArg args{};
                keyboard.makePreset(&args.keyboardConfig, nn::swkbd::Preset::Default);
                args.keyboardConfig.keyboardMode = nn::swkbd::KeyboardMode::ModeFull;
                args.keyboardConfig.isUseUtf8 = true;
                args.keyboardConfig.textMaxLength = MaxCharacters;
                args.keyboardConfig.textMinLength = 0;
                args.workBufSize = keyboard.getRequiredWorkBufferSize(false);
                auto work = std::make_unique<char[]>(args.workBufSize);
                args.workBuf = work.get();
                keyboard.setInitialTextUtf8(&args, mRefreshText);
                const auto outputSize = keyboard.getRequiredStringBufferSize();
                auto output = std::make_unique<char[]>(outputSize);
                nn::swkbd::String result(outputSize, output.get());
                mKeyboardFailed = keyboard.showKeyboard(&result, args) != 0;
                if (!mKeyboardFailed && keyboard.getExitReason() == nn::applet::ExitReason::Normal) {
                    mKeyboardTextTooLong = std::strlen(result.cstr()) >= sizeof(mRefreshText);
                    if (!mKeyboardTextTooLong) {
                        setRefreshText(result.cstr());
                        mParent->getSaveData()->queueSaveWrite();
                    }
                }
            }
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Set the text that will be displayed when a moon is collected.");
        ImGui::SameLine();
        if (ImGui::Button("Reset Text")) {
            setRefreshText("///////////////////////");
            mParent->getSaveData()->queueSaveWrite();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Reset the text that will be displayed when a moon is collected.");
    }
    if (mWasKeyboardOpen && !mIsKeyboardInUse) {
        setRefreshText(mKeyboardText);
        mParent->getSaveData()->queueSaveWrite();
        mWasKeyboardOpen = false;
    }
    if (mKeyboardTextTooLong)
        ImGui::TextDisabled("Text exceeds 23 UTF-8 bytes (usually 7 Japanese characters). Previous text kept; please enter a shorter name.");
    if (mKeyboardFailed)
        ImGui::TextDisabled("System keyboard unavailable on this game version. Use Set Text or a saved UTF-8 RefreshText setting.");
    return true;
}
