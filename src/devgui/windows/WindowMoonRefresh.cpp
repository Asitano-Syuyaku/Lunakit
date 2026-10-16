#include "devgui/windows/WindowMoonRefresh.h"

#include "nn/swkbd/swkbd.h"

#include <cstring>
#include <memory>

#include "devgui/DevGuiManager.h"
#include "devgui/savedata/DevGuiSaveData.h"
#include "imgui.h"

WindowMoonRefresh::WindowMoonRefresh(DevGuiManager* parent, const char* winName, bool isActiveByDefault)
    : WindowBase(parent, winName, isActiveByDefault) {}

bool WindowMoonRefresh::tryUpdateWinDisplay() {
    if (!WindowBase::tryUpdateWinDisplay())
        return false;

    if (ImGui::Checkbox("Reactivate Moons", &mIsGrayRefreshEnabled))
        mParent->getSaveData()->queueSaveWrite();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(
            "If enabled, moons will be reactivated after being collected.\nIf disabled, moons will remain grayed out after being collected.");
    ImGui::SameLine();
    if (ImGui::Checkbox("Disable Saving Moons", &mIsRefreshEnabled))
        mParent->getSaveData()->queueSaveWrite();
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
            // The system keyboard supplies Japanese kana/kanji conversion and UTF-8 output.
            nn::swkbd::ShowKeyboardArg args{};
            nn::swkbd::MakePreset(&args.keyboardConfig, nn::swkbd::Preset::Default);
            args.keyboardConfig.keyboardMode = nn::swkbd::KeyboardMode::ModeFull;
            args.keyboardConfig.isUseUtf8 = true;
            args.keyboardConfig.textMaxLength = MaxCharacters;
            args.keyboardConfig.textMinLength = 0;
            args.workBufSize = nn::swkbd::GetRequiredWorkBufferSize(false);
            auto work = std::make_unique<char[]>(args.workBufSize);
            args.workBuf = work.get();
            nn::swkbd::SetInitialTextUtf8(&args, mRefreshText);
            const auto outputSize = nn::swkbd::GetRequiredStringBufferSize();
            auto output = std::make_unique<char[]>(outputSize);
            nn::swkbd::String result(outputSize, output.get());
            mKeyboardFailed = nn::swkbd::ShowKeyboard(&result, args) != 0;
            if (!mKeyboardFailed && nn::swkbd::GetExitReason() == nn::applet::ExitReason::Normal) {
                mKeyboardTextTooLong = std::strlen(result.cstr()) >= sizeof(mRefreshText);
                if (!mKeyboardTextTooLong) {
                    setRefreshText(result.cstr());
                    mParent->getSaveData()->queueSaveWrite();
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
        ImGui::TextDisabled("System keyboard unavailable. Edit RefreshText in the LunaKit settings file instead.");
    return true;
}
