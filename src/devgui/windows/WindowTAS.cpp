#include "devgui/windows/WindowTAS.h"

#include "sead/heap/seadHeapMgr.h"

#include "devgui/DevGuiManager.h"
#include "devgui/categories/tas/CategoryTASReplay.h"
#include "devgui/categories/tas/CategoryTASScripts.h"
#include "ghost/GhostManager.h"
#include "helpers/ImGuiHelper.h"
#include "helpers/FileTimestamp.h"
#include "imgui.h"
#include "smo-tas/STAS.h"
#include "smo-tas/Rewind.h"

static bool canAllocateMonitor(std::size_t bytes, void* heap) {
    return bytes <= static_cast<sead::Heap*>(heap)->getMaxAllocatableSize(alignof(void*));
}

WindowTAS::WindowTAS(DevGuiManager* parent, const char* winName, bool isActiveByDefault)
    : WindowBase(parent, winName, isActiveByDefault),
      mScriptMonitor(TAS_SCRIPTPATH, FileTimestamp::read, canAllocateMonitor, mHeap),
      mReplayMonitor(REPLAY_SAVEPATH, FileTimestamp::read, canAllocateMonitor, mHeap) {
    createCategory<CategoryTASScripts>("Scripts", "TAS Scripts");
    createCategory<CategoryTASReplay>("Replay", "Replay TASes");
}

void WindowTAS::requestRefresh(bool mailbox) {
    if (mailbox || mMailboxPending) {
        mMailboxPending = 3;
        mRefreshFailed = false;
    }
    mScriptMonitor.requestRefresh();
    mReplayMonitor.requestRefresh();
}

void WindowTAS::updateFilesAndDrawNotification() {
    const double now = ImGui::GetTime();
    if (now >= mNotifyUntil)
        mNotification = 0;
    // No filesystem IPC while a script plays: each timestamp read is a service call
    // (and a log line on Yuzu), and a change could not apply to the running script anyway.
    auto* running = STAS::instance();
    const bool playing = running && running->isRunning();
    const bool automatic = mDetectFileChanges && !playing;
    if ((automatic && (mScriptMonitor.due(now) || mReplayMonitor.due(now))) ||
        mScriptMonitor.manual() || mReplayMonitor.manual() || mScriptMonitor.closing() || mReplayMonitor.closing() ||
        (mRefreshNeeded[0] && now >= mNextRefresh[0]) || (mRefreshNeeded[1] && now >= mNextRefresh[1])) {
        LK_SCOPE(WindowTAS_fileMonitor);
        sead::ScopedCurrentHeapSetter heapSetter(mHeap);
        auto* tas = STAS::instance();
        auto* ghosts = GhostManager::instance();
        if (!tas || !ghosts)
            return;

        for (unsigned attempt = 0; attempt < 2 && !(playing && mMailboxPending); ++attempt) {
            const unsigned index = (mNextMonitor + attempt) % 2;
            auto& monitor = index == 0 ? mScriptMonitor : mReplayMonitor;
            if (!monitor.due(now) || !(automatic || monitor.manual() || monitor.closing()))
                continue;
            mNextMonitor = 1 - index;
            const bool manual = monitor.manual();
            const auto result = monitor.step(now);
            if (manual && !monitor.manual() && result != FileMonitor::Result::BaselineReady) {
                mRefreshFailed = true;
                mMailboxPending &= ~(1u << index);
            }
            if (result == FileMonitor::Result::BaselineReady || result == FileMonitor::Result::ListChanged) {
                mRefreshNeeded[index] = true;
                mNotifyAfterRefresh[index] |= result == FileMonitor::Result::ListChanged;
            } else if (result == FileMonitor::Result::MetadataChanged) {
                mNotification |= 1u << index;
                mNotifyUntil = now + 2.0;
            }
            break;
        }
        for (unsigned index = 0; index < 2; ++index) {
            if (!mRefreshNeeded[index] || now < mNextRefresh[index])
                continue;
            mNextRefresh[index] = now + 1.0;
            auto& monitor = index == 0 ? mScriptMonitor : mReplayMonitor;
            nn::fs::DirectoryEntry* entries = nullptr;
            s64 count = 0;
            if (!monitor.copyEntries(entries, count) ||
                !(index == 0 ? tas->adoptDirectory(entries, count) : ghosts->adoptDirectory(entries, count))) {
                if (!monitor.manual()) {
                    mRefreshFailed = true;
                    mMailboxPending &= ~(1u << index);
                }
                continue;
            }
            if (!monitor.manual())
                mMailboxPending &= ~(1u << index);
            mRefreshNeeded[index] = false;
            if (mNotifyAfterRefresh[index]) {
                mNotification |= 1u << index;
                mNotifyUntil = now + 2.0;
                mNotifyAfterRefresh[index] = false;
            }
        }
    }
    if (mNotification) {
        const char* text = mNotification == 3 ? "TAS scripts and replays updated" :
                           mNotification == 1 ? "TAS scripts updated" : "TAS replays updated";
        const auto size = ImGui::CalcTextSize(text);
        const ImVec2 pos(ImGui::GetIO().DisplaySize.x - size.x - 32, 32);
        auto* draw = ImGui::GetForegroundDrawList();
        draw->AddRectFilled({pos.x - 12, pos.y - 8}, {pos.x + size.x + 12, pos.y + size.y + 8}, IM_COL32(20, 20, 20, 220), 6);
        draw->AddText(pos, IM_COL32(255, 255, 255, 255), text);
    }
}

bool WindowTAS::tryUpdateWinDisplay() {
    if (!WindowBase::tryUpdateWinDisplay())
        return false;
    float height = ImGui::GetWindowHeight();
    ImGui::SetCursorPosY(height - ImGui::GetFontSize() * 8.5);
    // TAS* tas = TAS::instance();
    STAS* tas = STAS::instance();
    if (!tas)
        return false;
    auto* ghostManager = GhostManager::instance();
    ImGui::Text("Loaded Script: %s", tas->getScriptName());
    ImGui::Checkbox("TAS", &isStartTAS);
    ImGui::SameLine();
    ImGui::Checkbox("Record", &isStartRecord);
    ImGui::SameLine();
    ImGui::Checkbox("Replay", &isStartReplay);
    if (ImGui::Button("Start")) {
        tas->mIsSpeedupDone = false;
        if (isStartTAS)
            tas->tryStartScript();
        if (isStartRecord)
            ghostManager->tryStartRecord();
        if (isStartReplay)
            ghostManager->tryStartReplay();
    }
    // End All sits next to Start, away from the Speed Mult slider.
    ImGui::SameLine();
    if (ImGui::Button("End All"))
        tas->stopTasks(7);
    ImGui::SameLine();
    bool absolute = tas->mIsUseAbsJoystick;
    if (ImGui::Checkbox("Absolute Joystick", &absolute))
        tas->setAbsoluteJoystick(absolute);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Can be toggled using L-Stick while a TAS is running");
    ImGui::PushItemWidth(160);
    u32 speed = tas->userSpeed();
    if (ImGuiHelper::SliderUInt("Speed Mult", &speed, 1, 10))
        tas->setUserSpeed(speed);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Breaks some cutscenes if multiple of 5");
    ImGui::PopItemWidth();
    if (ImGui::Button("Refresh Directories")) {
        requestRefresh();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Detect File Changes", &mDetectFileChanges) && !mDetectFileChanges) {
        mRefreshNeeded[0] = mRefreshNeeded[1] = false;
        mNotifyAfterRefresh[0] = mNotifyAfterRefresh[1] = false;
        if (mMailboxPending) {
            mRefreshFailed = true;
            mMailboxPending = 0;
        }
        mScriptMonitor.suspend();
        mReplayMonitor.suspend();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(mScriptMonitor.timestampsUnavailable() || mReplayMonitor.timestampsUnavailable() ?
                              "Timestamp checks unavailable for some files. Refresh Directories is always available." :
                              "Automatically checks modification times and sizes. Refresh Directories is always available.");

    if (tas->isRunning())
        ImGui::Text("TAS is running (%ld/%u)", tas->getCurFrame(), tas->getFrameCount());
    else
        ImGui::Text("TAS is not running.");

    if (tas->hasUnavailableMotion())
        ImGui::TextWrapped("Motion input unavailable for one or more controller sides.");

    ImGui::SeparatorText("Rewind");
    const u32 current = tas->getCurFrame() < 0 ? 0 : static_cast<u32>(tas->getCurFrame());
    static u32 target = 0;
    static bool editing = false;
    if (!editing)
        target = current;
    ImGui::BeginDisabled(tas->rewinding());
    ImGui::InputScalar("Target Frame", ImGuiDataType_U32, &target);
    editing = editing || ImGui::IsItemActive();
    if (ImGui::Button("Rewind to Frame")) {
        tas->rewindTo(target);
        editing = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("-1 s"))
        tas->rewindTo(rewindTas::back(current, 60));
    ImGui::SameLine();
    if (ImGui::Button("-5 s"))
        tas->rewindTo(rewindTas::back(current, 300));
    ImGui::BeginDisabled(!tas->canRestartScene());
    if (ImGui::Button("Restart Scene"))
        tas->restartScene();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Restart this scene from where the TAS entered it and keep playing.\nReload Scene does the same while a TAS is running.");
    ImGui::EndDisabled();
    if (tas->rewinding()) {
        editing = false;
        ImGui::Text("Rewinding... frame %u / %u", current, tas->target());
    }
    if (tas->hasRewindDivergence()) {
        ImGui::TextColored(ImVec4(1.f, 0.8f, 0.3f, 1.f), "Replay left the original run at frame %lld",
                           static_cast<long long>(tas->rewindDivergenceFrame()));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Play from here on may not match the original run.\n"
                              "No new checkpoints are saved until the next rewind,\n"
                              "so Restart Scene keeps using the original ones.");
    }

    return true;
}
