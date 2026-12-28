
/*
    Looking for LunaKit code?
    Head to src/devgui/DevGuiManager.h to get started!
*/

#include "compat/GameVersion.h"
#include "primitives/PrimitiveQueue.h"
#include "hk/gfx/ImGuiBackendNvn.h"
#include "hk/hook/Replace.h"
#include "hk/hook/Trampoline.h"
#include "hk/svc/api.h"
#include "hk/svc/cpu.h"

#include "nn/fs/fs_directories.h"
#include "nn/fs/fs_files.h"
#include "nn/fs/fs_mount.h"
#include "nn/nifm.h"

#include "sead/basis/seadNew.h"
#include "sead/filedevice/nin/seadNinFileDeviceBaseNin.h"
#include "sead/filedevice/seadFileDeviceMgr.h"
#include "sead/filedevice/seadPath.h"
#include "sead/gfx/seadPrimitiveRenderer.h"
#include "sead/heap/seadExpHeap.h"
#include "sead/heap/seadHeapMgr.h"
#include "sead/prim/seadSafeString.h"
#include "sead/resource/seadArchiveRes.h"

#include "al/Library/Base/StringUtil.h"
#include "al/Library/LiveActor/ActorInitInfo.h"
#include "al/Library/LiveActor/LiveActor.h"
#include "al/Library/LiveActor/LiveActorKit.h"
#include "al/Library/Camera/CameraDirector.h"
#include "al/Library/Memory/HeapUtil.h"
#include "al/Library/Nerve/NerveUtil.h"
#include "al/Library/Scene/Scene.h"
#include "al/Library/Sequence/Sequence.h"
#include "al/Library/System/GameSystemInfo.h"
#include "al/Project/Draw/GpuPerf.h"
#include "al/Project/File/FileLoader.h"

#include "agl/common/aglDrawContext.h"

#include "game/Player/PlayerFunction.h"
#include "game/Sequence/HakoniwaSequence.h"
#include "game/System/Application.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolder.h"
#include "game/Player/PlayerActorBase.h"
#include "game/System/GameSystem.h"
#include "game/Util/DemoUtil.h"

#include "custom/al/Library/Collision/CustomKCollisionServer.h"
#include "custom/al/Library/Execute/CustomActorExecuteInfo.h"
#include "custom/Install130.h"
#include "smo-tas/KfrTrace130.h"
#include "custom/game/Scene/StageScene.h"

#include <cstring>
#include <cstdio>
#include <atomic>
#include <new>
#include <typeinfo>

#include "Imgui.hpp"
#include "camera/ObserverCameraResearch.h"
#include "camera/ObserverCamera.h"
#include "camera/ObserverClippedDraw.h"
#include "camera/ScopedObserverCameraDraw.h"
#include "devgui/DevGuiHooks.h"
#include "devgui/DevGuiManager.h"
#include "devgui/windows/WindowActorBrowse2.h"
#include "devgui/windows/WindowFreecam.h"
#include "devgui/settings/SettingsHooks.h"
#include "devgui/windows/WindowInput.h"
#include "devgui/windows/WindowStagePause.h"
#include "devgui/windows/WindowTAS.h"
#include "devgui/windows/WindowTASTools.h"
#include "ghost/GhostManager.h"
#include "helpers/ExecuteHelper.h"
#include "helpers/CaptureHelper.h"
#include "helpers/FallRescue.h"
#include "helpers/GetHelper.h"
#include "helpers/InputHelper.h"
#include "helpers/ShaderHelper.h"
#include "imgui.h"
#include "logger/Logger.hpp"
#include "smo-tas/STAS.h"

#ifdef LUNAKIT_TAS_DETERMINISM
#include "camera/TasDeterminism.h"
#endif
namespace {
alignas(al::Projection) unsigned char sProjectionBackupBytes[sizeof(al::Projection)];
al::Projection* sProjectionBackup = nullptr;
std::atomic_flag sProjectionBusy = ATOMIC_FLAG_INIT;
class ObserverProjectionOverride {
public:
    ObserverProjectionOverride(al::Projection& projection, float fovy) : mProjection(projection) {
        if (fovy < 0.f) { mReady = true; return; }
        if (sProjectionBusy.test_and_set(std::memory_order_acquire)) return;
        mLocked = true;
        if (!sProjectionBackup) sProjectionBackup = ::new (sProjectionBackupBytes) al::Projection();
        sProjectionBackup->copyFrom(projection);
        projection.setProj(projection.mNear,projection.mFar,fovy * (3.14159265358979323846f/180.f),projection.mAspect);
        projection.setOffset(sProjectionBackup->mOffset);
        projection.calcMtx();
        mReady = true;
    }
    ~ObserverProjectionOverride() {
        if (!mLocked) return;
        mProjection.copyFrom(*sProjectionBackup);
        sProjectionBusy.clear(std::memory_order_release);
    }
    bool ready() const { return mReady; }
private:
    al::Projection& mProjection;
    bool mReady = false, mLocked = false;
};
}

static void logTestBCamera(al::Scene* scene) {
    if (!ObserverCamera::frameLogEnabled()) return;
    auto* tas = STAS::instance();
    if (!tas || !tas->isRunning()) return;
    const auto frame = static_cast<long long>(tas->getCurFrame());
    if (!scene || scene != tryGetScene() || !scene->mIsAlive || !isInStageScene(scene)) {
        char line[96];
        std::snprintf(line,sizeof(line),"OBSERVER_TESTB frame=%lld unavailable\n",frame);
        hk::svc::OutputDebugString(line,std::strlen(line));
        return;
    }
    auto* kit = scene->getLiveActorKit();
    auto* director = kit ? kit->getCameraDirector() : nullptr;
    auto* updater = director && director->mPoseUpdaters && director->mCountCameraPoseUpdaters > 0 ? director->mPoseUpdaters[0] : nullptr;
    if (!updater || !updater->mProjection) {
        char line[96];
        std::snprintf(line,sizeof(line),"OBSERVER_TESTB frame=%lld unavailable\n",frame);
        hk::svc::OutputDebugString(line,std::strlen(line));
        return;
    }
    const auto& camera = updater->mLookAtCamera;
    const auto* projection = updater->mProjection;
    const float values[] = {camera.mPos.x,camera.mPos.y,camera.mPos.z,camera.mAt.x,camera.mAt.y,camera.mAt.z,
                            camera.mUp.x,camera.mUp.y,camera.mUp.z,projection->getFovy(),projection->getNear(),projection->getFar()};
    unsigned bits[12];
    static_assert(sizeof(bits) == sizeof(values));
    std::memcpy(bits,values,sizeof(bits));
    char line[256];
    std::snprintf(line,sizeof(line),"OBSERVER_TESTB frame=%lld abs=%u pose=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x\n",
                frame, static_cast<unsigned>(tas->mIsUseAbsJoystick),bits[0],bits[1],bits[2],bits[3],bits[4],bits[5],
                bits[6],bits[7],bits[8],bits[9],bits[10],bits[11]);
    hk::svc::OutputDebugString(line,std::strlen(line));
}

void runTas(al::Scene* scene) {
    LK_SCOPE(runTas);
    auto* tas = STAS::instance();
    if (!tas || al::isNerve(scene, &StageSceneNrvStagePause::sInstance))
        return;

    if (tas->mSpeedupFrame > 0 && !tas->mIsSpeedupDone && tas->isRunning()) {
        if (tas->getCurFrame() == tas->mSpeedupFrame) {
            WindowStagePause* win = DevGuiManager::instance()->getWindow<WindowStagePause>(windowNameStagePause);
            if (win)
                win->tryTogglePause();
            tas->mIsSpeedupDone = true;
            // If pausing failed, advance the script with the game frame.
            if (al::isNerve(scene, &StageSceneNrvStagePause::sInstance))
                return;
        }
    }

    // The event handler does the acquire load before accessing loader data.
    if (tas->hasStartTasks() && !tas->resolvePendingStart(scene))
        return;
    tas->prepareFrame(scene);
    tas->setScene(scene);
    tas->updateNerve();
    auto* ghostManager = GhostManager::instance();
    ghostManager->setScene(scene);
    ghostManager->updateNerve();
    ghostManager->updateGhostNerve();
}

static void updateObserver(al::Scene* scene);

HkTrampoline RunTasHookScene = [](TrampolineStatic(), al::Scene* scene) -> void {
    LK_SCOPE(RunTasHookScene);
    ObserverCameraResearch::traceScene(ObserverCameraResearch::SceneTrace::Event::MovementBegin, scene);
    struct DummyReaderScope {
        al::Scene* scene;
        std::uint32_t epoch;
        ~DummyReaderScope() { ObserverCameraResearch::endDummyReader(scene, epoch); }
    } dummyReader{scene, ObserverCameraResearch::beginDummyReader(scene)};
    al::NerveKeeper* sceneNerveKeeper = scene->getNerveKeeper();
    if (!sceneNerveKeeper) {
        ObserverCameraResearch::traceScene(ObserverCameraResearch::SceneTrace::Event::MovementEnd, scene);
        return;
    }

    const al::Nerve* sceneNerve = sceneNerveKeeper->getCurrentNerve();
    // Both images use this exact RTTI name. Cache the singleton nerve pointer to
    // avoid RTTI + strcmp on every scene movement during normal play and fast-forward.
    if (sceneNerve) {
        static const al::Nerve* sLastSceneNerve = nullptr;
        static bool sLastIsLoadWait = false;
        if (sceneNerve != sLastSceneNerve) {
            sLastIsLoadWait = strcmp(typeid(*sceneNerve).name(), "N12_GLOBAL__N_125TitleMenuSceneNrvLoadWaitE") == 0;
            sLastSceneNerve = sceneNerve;
        }
        if (!sLastIsLoadWait)
            runTas(scene);
    }

    ObserverCameraResearch::runCloneTest(scene);
    ObserverCameraResearch::runPrivateCloneTest(scene);
    ObserverCameraResearch::runPrivateCollisionCloneTest(scene);
    const auto phaseFrame = ObserverCameraResearch::beginPhaseFrame(scene);
#ifdef LUNAKIT_TAS_DETERMINISM
    const bool tasPaused = al::isNerve(scene, &StageSceneNrvStagePause::sInstance);
    const auto inputs = TasDeterminism::sampleInputs();
#endif
    const bool advancing = WindowStagePause::awaitingMovement == scene && !al::isNerve(scene, &StageSceneNrvStagePause::sInstance);
    STAS::updateTeleportCamera(scene);
    const bool rescue = FallRescue::begin(scene);
    orig(scene);
    if (rescue)
        FallRescue::end(scene);
    if (advancing)
        WindowStagePause::awaitingMovement = nullptr;
    logTestBCamera(scene);
    updateObserver(scene);
#ifdef LUNAKIT_TAS_DETERMINISM
    TasDeterminism::record(scene, inputs, tasPaused);
#endif
    ObserverCameraResearch::endPhaseFrame(scene, phaseFrame);
    if (auto* tas = STAS::instance())
        tas->finishFrame(rescue ? scene : nullptr);
    else if (rescue)
        FallRescue::finishReload(scene);
    ObserverCameraResearch::traceScene(ObserverCameraResearch::SceneTrace::Event::MovementEnd, scene);
};

HkTrampoline SceneEndInitHook = [](TrampolineStatic(), al::Scene* scene, const al::ActorInitInfo& info) -> void {
    LK_SCOPE(SceneEndInitHook);
    CaptureHelper::forgetHold();
    FallRescue::sceneInit(scene);
    if (scene && al::isEqualString(scene->mName.cstr(), "StageScene")) {
        ObserverCamera::resetScene();
        ObserverCameraResearch::resetForScene(scene);
        if (auto* tas = STAS::instance())
            tas->stageInitialized(scene);
    }
    if (auto* manager = DevGuiManager::instance()) {
        if (auto* browser = manager->getWindow<WindowActorBrowse2>(windowNameActorBrowse2))
            browser->resetScene();
    }
    GhostManager::instance()->setScene(scene);
    GhostManager::instance()->init(info);
    orig(scene, info);
};

HkTrampoline CreateFileDeviceMgr = [](TrampolineStatic(), sead::FileDeviceMgr* thisPtr) -> void {
    orig(thisPtr);
    thisPtr->mMountedSd = nn::fs::MountSdCardForDebug("sd");
    sead::NinFileDeviceBase* sdFileDevice = new sead::NinFileDeviceBase("sd", "sd");
    thisPtr->mount(sdFileDevice);
};

HkTrampoline RedirectFileDevice = [](TrampolineStatic(), sead::FileDeviceMgr* thisPtr, sead::SafeString& path,
                                     sead::BufferedSafeString* pathNoDrive) -> sead::FileDevice* {
    sead::FixedSafeString<32> driveName;
    sead::FileDevice* device;

    if (!sead::Path::getDriveName(&driveName, path)) {
        sead::FixedSafeString<0xff> nPath;
        nPath.format("LunaKit/%s", path.cstr());
        device = thisPtr->findDevice("sd");
        if (!(device && device->isExistFile(nPath))) {
            device = thisPtr->getDefaultFileDevice();
            if (!device)
                return nullptr;
        } else {
            if (pathNoDrive)
                pathNoDrive->copy(nPath);
            return device;
        }
    } else
        device = thisPtr->findDevice(driveName);

    if (!device)
        return nullptr;

    if (pathNoDrive != nullptr)
        sead::Path::getPathExceptDrive(pathNoDrive, path);

    return device;
};

HkTrampoline FileLoaderLoadArc = [](TrampolineStatic(), al::FileLoader* thisPtr, const sead::SafeString& path, const char* ext,
                                    sead::FileDevice* device) -> sead::ArchiveRes* {
    sead::FileDevice* sdFileDevice = sead::FileDeviceMgr::instance()->findDevice("sd");

    sead::FixedSafeString<0xff> nPath;
    nPath.format("LunaKit/%s", path.cstr());

    if (sdFileDevice && sdFileDevice->isExistFile(nPath)) {
        return orig(thisPtr, nPath, ext, sdFileDevice);
    }

    return orig(thisPtr, path, ext, device);
};

HkTrampoline FileLoaderIsExistFile = [](TrampolineStatic(), al::FileLoader* thisPtr, const sead::SafeString& path, sead::FileDevice* device) -> bool {
    sead::FileDevice* sdFileDevice = sead::FileDeviceMgr::instance()->findDevice("sd");

    sead::FixedSafeString<0xff> nPath;
    nPath.format("LunaKit/%s", path.cstr());

    if (sdFileDevice && sdFileDevice->isExistFile(nPath)) {
        return orig(thisPtr, nPath, sdFileDevice);
    }

    return orig(thisPtr, path, device);
};

HkTrampoline FileLoaderIsExistArchive = [](TrampolineStatic(), al::FileLoader* thisPtr, const sead::SafeString& path, sead::FileDevice* device) -> bool {
    sead::FileDevice* sdFileDevice = sead::FileDeviceMgr::instance()->findDevice("sd");

    sead::FixedSafeString<0xff> nPath;
    nPath.format("LunaKit/%s", path.cstr());

    if (sdFileDevice && sdFileDevice->isExistFile(nPath)) {
        return orig(thisPtr, nPath, sdFileDevice);
    }

    return orig(thisPtr, path, device);
};

void seadPrint(const char* format, ...) {
    va_list args;
    va_start(args, format);
    // Includes the game's exception diagnostics: never send over sockets here.
    Logger::logDebug(format, args);
    va_end(args);
}

HkReplaceVarArgs ReplaceSeadPrint = seadPrint;

HkTrampoline DisableSocketInit = [](TrampolineStatic()) -> void {};
static sead::Heap* lkHeap;

// Names the heap of a failed allocation before the game's own handler halts,
// so an out-of-memory abort in the log says which heap ran out.
class AllocFailedLogger : public sead::IDelegate1<const sead::HeapMgr::AllocFailedCallbackArg*> {
public:
    void invoke(const sead::HeapMgr::AllocFailedCallbackArg* arg) override {
        if (arg && arg->heap) {
            // The heap lock is recursive, so the failing heap can still be queried here.
            char line[256];
            std::snprintf(line, sizeof(line), "HEAP_ALLOC_FAILED heap=%s size=%zu align=%d heapSize=%zu free=%zu maxAlloc=%zu\n",
                          arg->heap->getName().cstr(), arg->request_size, arg->request_alignment, arg->heap->getSize(),
                          arg->heap->getFreeSize(), arg->heap->getMaxAllocatableSize(8));
            hk::svc::OutputDebugString(line, std::strlen(line));
        }
        if (mOriginal)
            mOriginal->invoke(arg);
    }
    sead::HeapMgr::IAllocFailedCallback* mOriginal = nullptr;
};
static AllocFailedLogger sAllocFailedLogger;

static void installAllocFailedLogger() {
    // The game sets its handler once at boot; wrap it as soon as it exists.
    auto* manager = sead::HeapMgr::instance();
    if (!manager || manager->mAllocFailedCallback == &sAllocFailedLogger)
        return;
    sAllocFailedLogger.mOriginal = manager->mAllocFailedCallback;
    manager->mAllocFailedCallback = &sAllocFailedLogger;
}

void draw() {
    LK_SCOPE(draw);
    installAllocFailedLogger();
    agl::DrawContext* drawContext = Application::instance()->mDrawSystemInfo->drawContext;

    ImGui::NewFrame();
    if (auto* tasWindow = DevGuiManager::instance()->getWindow<WindowTAS>(windowNameTas))
        tasWindow->updateFilesAndDrawNotification();
    if (auto* toolsWindow = DevGuiManager::instance()->getWindow<WindowTASTools>(windowNameTasTools))
        toolsWindow->drawObserverStatus();
    WindowInput* inp = DevGuiManager::instance()->getWindow<WindowInput>(windowNameInput);
    if (inp) {
        inp->drawInputDisplay();
        inp->drawInputDisplayP2();
    }

    DevGuiManager::instance()->updateDisplay();

    ImGui::Render();
    hk::gfx::ImGuiBackendNvn::instance()->draw(ImGui::GetDrawData(), drawContext->getCommandBuffer()->ToData()->pNvnCommandBuffer);
};

HkTrampoline GameSystemInit = [](TrampolineStatic(), GameSystem* thisPtr) -> void {
    nn::nifm::Initialize();

    // creates heap for LunaKit at 10MB directly off the Stationed heap
    lkHeap = sead::ExpHeap::create(10_MB, "LunaKitHeap", al::getStationedHeap(), 8, sead::Heap::HeapDirection::cHeapDirection_Forward, false);
    lkHeap->enableLock(true);

    Logger::instance().init(lkHeap);
    if (Logger::instance().isSocketInitialized())
        DisableSocketInit.installAtSym<"_ZN2nn6socket10InitializeEPvmmi">();

    imgui::setup(lkHeap);

    ExecuteHelper::createInstance(lkHeap);
    ShaderHelper::createInstance(lkHeap);

    al::CustomActorExecuteInfo::installHooks();
    al::CustomKCollisionServer::installHooks();

    DevGuiManager::createInstance(lkHeap);
    DevGuiManager::instance()->init(lkHeap);

    // create TAS instance on LunaKit heap
    STAS::createInstance(lkHeap);
    STAS::instance()->setCheckpointScratchParent(imgui::sImGuiHeap);

    // create GhostManager instance on LunaKit heap
    GhostManager::createInstance(lkHeap);

    orig(thisPtr);

    InputHelper::initKBM();
};

HkTrampoline UpdateLunaKit = [](TrampolineStatic(), HakoniwaSequence* thisPtr) -> void {
    LK_SCOPE(UpdateLunaKit);
    orig(thisPtr);
    auto* gui = DevGuiManager::instance();
    gui->update();
    gui->getPrimitiveQueue()->render();
};

HkTrampoline DrawMainHook = [](TrampolineStatic(), GameSystem* system) -> void {
    LK_FRAME(DrawMainHook);
    ObserverCamera::Draw observer;
    if (ObserverCamera::prepareDraw(observer)) {
        auto& updater = *observer.updater;
        ObserverProjectionOverride projection(*updater.mProjection,observer.fovyDegree);
        if (!projection.ready()) {
            orig(system);
        } else {
        auto& camera = updater.mLookAtCamera;
        struct CameraRestore {
            sead::LookAtCamera& camera;
            sead::Vector3f pos, at, up;
            sead::Matrix34f matrix;
            ~CameraRestore() { camera.mPos = pos; camera.mAt = at; camera.mUp = up; camera.getMatrix() = matrix; }
        } restore{camera,camera.mPos,camera.mAt,camera.mUp,camera.getMatrix()};
        camera.mPos = observer.pose.position;
        camera.mAt = observer.pose.target;
        camera.mUp = observer.pose.up;
        camera.updateViewMatrix();
        orig(system);
        }
    } else {
        orig(system);
    }

    imgui::updateImGuiInput();
    InputHelper::updatePadState();
    draw();
};

// StageScene and screen capture both use drawMain. Keep one real draw (and
// one GUI update) per display. Never re-enter drawMain from the update loop.
static const char* batchRefusal(HakoniwaSequence* seq, StageScene* stage) {
    if (!stage || tryGetStageScene(seq) != stage)
        return "stage";
    auto* sequenceKeeper = seq->getNerveKeeper();
    if (!sequenceKeeper || sequenceKeeper->isNewNerve() || !sequenceKeeper->mCurrentNerve)
        return "sequence-nerve";
    // LoadStage can already own a live scene. Only PlayStage drives its
    // regular movement. Its first step also finishes the load/wipe handoff.
    static const void* sPlayStageNerve = nullptr;
    if (sequenceKeeper->mCurrentNerve != sPlayStageNerve) {
        if (strcmp(typeid(*sequenceKeeper->mCurrentNerve).name(), "N12_GLOBAL__N_128HakoniwaSequenceNrvPlayStageE"))
            return "sequence";
        sPlayStageNerve = sequenceKeeper->mCurrentNerve;
    }
    if (sequenceKeeper->getCurrentStep() <= 0)
        return "sequence-step";
    auto* keeper = stage->getNerveKeeper();
    if (!keeper || keeper->isNewNerve() || !keeper->mCurrentNerve)
        return "stage-nerve";
    // Give each nerve boundary a real draw (including screen captures).
    // The following movement can batch, even if a demo owns the player.
    if (keeper->getCurrentStep() <= 0)
        return "stage-step";
    static const void* sLastAllowedStageNerve = nullptr;
    if (keeper->mCurrentNerve != sLastAllowedStageNerve) {
        const char* name = typeid(*keeper->mCurrentNerve).name();
        constexpr char local[] = "N12_GLOBAL__N_1";
        if (strncmp(name, local, sizeof(local) - 1))
            return "stage-nerve";
        name += sizeof(local) - 1;
        while (*name >= '0' && *name <= '9')
            ++name;
        // Both images use StageSceneNrvDemo* for in-stage cinematics (including
        // ShineGet and Talk). SkipDemo, wipes/warps, menus, pause, snapshot,
        // death and unknown states may need a draw or outer-frame services.
        constexpr char demo[] = "StageSceneNrvDemo";
        if (strcmp(name, "StageSceneNrvPlayE") && strncmp(name, demo, sizeof(demo) - 1) &&
            strcmp(name, "StageSceneNrvStartStageBgmE") && strcmp(name, "StageSceneNrvArriveAtCheckpointE"))
            return "stage-state";
        sLastAllowedStageNerve = keeper->mCurrentNerve;
    }
    if (!tryGetPlayerActor(stage))
        return "no-player";
    auto* holder = tryGetGameDataHolder(seq);
    if (!holder)
        return "no-holder";
    if (holder->mIsStageChanging)
        return "stage-changing";
    return holder->mIsStageEnding ? "stage-ending" : nullptr;
}

static const char* pauseRefusal(WindowStagePause* win) {
    if (!win)
        return "no-pause-window";
    if (win->isPausing())
        return "pausing";
    if (win->getStagePaused())
        return "paused";
    return win->pauseRequested() ? "pause-requested" : nullptr;
}

// Refusal reasons are normal (demos, wipes, scene steps): only profiling
// builds and the host test trace them.
static void logBatchRefusal(const char* reason) {
#if defined(LUNAKIT_PROFILE) || defined(LUNAKIT_TEST_TRACE)
    static const char* last = nullptr;
    if (reason && (!last || strcmp(last, reason)))
        Logger::log("TAS speedup: single update reason=%s\n", reason);
    last = reason;
#else
    (void)reason;
#endif
}

template<class Update>
static void runTasUpdates(HakoniwaSequence* seq, STAS* tas, WindowStagePause* win, Update update) {
    LK_SCOPE(runTasUpdates);
    auto* stage = tryGetStageScene(seq);
    const bool timed = tas->seeking();
    const auto start = timed ? hk::svc::getSystemTick() : 0;
    const auto budget = timed ? hk::svc::getSystemTickFrequency() * 14 / 1000 : 0;
    auto frame = tas->getCurFrame();
    const char* reason = batchRefusal(seq, stage);
    // ControllerMgr has already prepared the first update. Recheck all stop
    // conditions *after* each movement, including the last one in a batch.
    for (u32 count = 1; ; ++count) {
        update();
        ++frame;
        if (!reason) {
            if (!tas->isRunning())
                reason = "stopped";
            else if (tas->seeking() != timed)
                reason = "seek-changed";
            else if (tas->mIsSpeedupDone)
                reason = "speedup-done";
            else if (tas->getCurFrame() != frame)
                reason = "frame-progress";
            else
                reason = pauseRefusal(win);
        }
        if (!reason && tas->mSpeedupFrame && frame >= tas->mSpeedupFrame)
            reason = "speedup-frame";
        if (!reason && (timed ? hk::svc::getSystemTick() - start >= budget : count >= tas->mSpeed))
            reason = timed ? "seek-budget" : "speed-limit";
        if (!reason)
            reason = batchRefusal(seq, stage);
        if (!reason && !tas->advanceControllers())
            reason = "controller";
        if (reason) {
            logBatchRefusal(count == 1 ? reason : nullptr);
            break;
        }
    }
}

// Both hooks run on the movement thread. A speedup batch has one display
// and one physical pad sample. A movement can schedule its observer update
// here without predicting whether a later movement will be refused.
namespace al { class Scene; }
namespace {
struct ObserverBatch {
    static inline ObserverBatch* active = nullptr;
    ObserverBatch* previous = active;
    al::Scene* last = nullptr;
    void (*follow)(al::Scene*) = nullptr;

    ObserverBatch() { active = this; }
    ~ObserverBatch() {
        active = previous;
        if (follow) follow(last);
    }
};
}

HkTrampoline RunTasHook = [](TrampolineStatic(), HakoniwaSequence* seq) -> void {
    LK_SCOPE(RunTasHook);
    auto* tas = STAS::instance();
    if (tas) {
        tas->tickReloadWait();
        tas->pollMailbox();
    }
    if (tas && !tas->mIsSpeedupDone && (tas->mSpeed > 1 || tas->seeking()) && tas->isRunning()) {
        auto* win = DevGuiManager::instance()->getWindow<WindowStagePause>(windowNameStagePause);
        if (const char* reason = pauseRefusal(win)) {
            logBatchRefusal(reason);
        } else {
            ObserverBatch observerBatch;
            runTasUpdates(seq, tas, win, [&] { orig(seq); });
            return;
        }
    }
    orig(seq);
};

static void updateObserver(al::Scene* scene) {
    auto* batch = ObserverBatch::active;
    // Keep per-movement Test B captures paired. update() rechecks against
    // the current live scene before dereferencing a deferred scene pointer.
    if (batch && ObserverCamera::enabled() && !ObserverCamera::frameLogEnabled()) {
        batch->last = scene;
        batch->follow = ObserverCamera::update;
    } else {
        ObserverCamera::update(scene);
    }
}

namespace {
constexpr char bootPath[] = "lk130:/lunakit130/boot.log";
bool bootFileReady;
bool bootFileOpen;
nn::fs::FileHandle bootFile;
size_t bootOffset;
uint64_t bootWriteTicks;

unsigned long bootUs(uint64_t ticks) {
    return ticks * 1000000 / hk::svc::getSystemTickFrequency();
}

struct BootTimer {
    uint64_t start = hk::svc::getSystemTick();

    unsigned long lapUs() {
        const auto now = hk::svc::getSystemTick();
        const auto elapsed = now - start;
        start = now;
        return bootUs(elapsed);
    }
};

struct InitTimes {
    unsigned long heap, logger, imgui, helpers, gui;
};

// Reuse one handle per install phase, never across the game's own initialization.
void closeBootLog() {
    if (bootFileOpen) {
        nn::fs::CloseFile(bootFile);
        bootFileOpen = false;
    }
}

void writeBootLine(const char* line, size_t size) {
    hk::svc::OutputDebugString(line, size);
    if (!bootFileReady)
        return;

    const auto start = hk::svc::getSystemTick();
    if (!bootFileOpen) {
        if (nn::fs::OpenFile(&bootFile, bootPath, nn::fs::OpenMode_Write | nn::fs::OpenMode_Append)
                .GetInnerValueForDebug()) {
            bootFileReady = false;
            return;
        }
        bootFileOpen = true;
    }
    // Keep the last diagnostic on disk even if the next hook fails to return.
    const auto result = nn::fs::WriteFile(bootFile, bootOffset, line, size,
        nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush));
    bootWriteTicks += hk::svc::getSystemTick() - start;
    if (result.GetInnerValueForDebug()) {
        bootFileReady = false;
        closeBootLog();
        return;
    }
    bootOffset += size;
}

template <typename... Args>
void bootLog(const char* format, Args... args) {
    if constexpr (sizeof...(args) == 0) {
        writeBootLine(format, std::strlen(format));
    } else {
        char line[384];
        std::snprintf(line, sizeof(line), format, args...);
        writeBootLine(line, std::strlen(line));
    }
}

void startBootLog(const char* version) {
    const auto* main = hk::ro::getMainModule();
    const auto* id = main ? main->getBuildId() : nullptr;
    const auto* name = main ? main->getVersionName() : nullptr;
    char hex[65] = "unavailable";
    if (id) {
        constexpr char digits[] = "0123456789abcdef";
        for (size_t i = 0; i < 32; ++i) {
            hex[i * 2] = digits[id[i] >> 4];
            hex[i * 2 + 1] = digits[id[i] & 15];
        }
    }
    nn::fs::MountSdCardForDebug("lk130");
    nn::fs::CreateDirectory("lk130:/lunakit130");
    nn::fs::DeleteFile(bootPath);
    bootOffset = 0;
    bootWriteTicks = 0;
    bootFileReady = !nn::fs::CreateFile(bootPath, 0).GetInnerValueForDebug();
    bootLog("[LunaKit] hkMain version=%s main=0x%lx build_id=%s sail=%s index=%d\n",
            version, main ? main->text().start() : 0UL, hex, name ? name : "unavailable",
            main ? main->getVersionIndex() : -1);
}

struct BootHook130 {
    const char* name;
    uintptr_t offset;
    uint32_t original;
    uintptr_t (*resolve)();
    bool (*install)(uintptr_t);
};

bool inBranchRange130(uintptr_t address) {
    const auto self = hk::ro::getSelfModule()->text();
    constexpr uintptr_t reach = 1u << 27;
    return self.start() + reach > address + 4 && address + reach > self.end();
}

bool installChecked130(const BootHook130& hook) {
    const auto text = hk::ro::getMainModule()->text();
    const auto address = text.start() + hook.offset;
    const auto resolved = hook.resolve();
    bootLog("[LunaKit] %s address=0x%lx expected=0x%08x symbol=0x%lx\n",
            hook.name, address, hook.original, resolved);
    if (text.size() < hook.offset + sizeof(uint32_t)) {
        bootLog("[LunaKit] skipped: outside main text\n");
        return false;
    }
    const auto actual = *reinterpret_cast<const uint32_t*>(address);
    bootLog("[LunaKit] actual=0x%08x\n", actual);
    const char* reason = !inBranchRange130(address) ? "branch out of range" :
                         resolved != address ? "symbol mismatch" :
                         actual != hook.original ? "instruction mismatch" :
                         !hook.install(address) ? "installAtPtr failed" : nullptr;
    if (reason)
        bootLog("[LunaKit] %s skipped: %s\n", hook.name, reason);
    else
        bootLog("[LunaKit] %s installed\n", hook.name);
    return !reason;
}

// SDK exports have no fixed main offset or reference word in L2. Only
// accept stack frame setup instructions that can be copied verbatim.
bool sdkEntry130(const char* name, uintptr_t address) {
    const auto* sdk = hk::ro::getSdkModule();
    if (!sdk || !sdk->getBuildId() || !sdk->isVersion("130")) {
        bootLog("[LunaKit] %s skipped: SDK build mismatch\n", name);
        return false;
    }
    if ((address & 3) || address < sdk->text().start() ||
        address >= sdk->text().end() || !inBranchRange130(address)) {
        bootLog("[LunaKit] %s skipped: invalid SDK address or branch range 0x%lx\n", name, address);
        return false;
    }
    const auto word = *reinterpret_cast<const uint32_t*>(address);
    const bool valid = ((word & 0xffe003e0) == 0xa9a003e0 || // stp Xt, Xt2, [sp, #-imm]!
                        (word & 0xfff80fe0) == 0xf8180fe0 || // str Xt, [sp, #-imm]!
                        (word & 0xffc03fff) == 0xd10003ff);  // sub sp, sp, #imm
    bootLog("[LunaKit] %s actual=0x%08x %s\n", name, word,
            valid ? "SDK prologue" : "skipped: unexpected SDK instruction");
    return valid;
}

HkTrampoline UpdateLunaKit130 = [](TrampolineStatic(), HakoniwaSequence* sequence) -> void {
    LK_SCOPE(UpdateLunaKit130);
    orig(sequence);
    DevGuiManager::instance()->update();
};

bool initCommon130(InitTimes& times) {
    BootTimer timer;
    auto* parent = al::getStationedHeap();
    if (parent)
        lkHeap = sead::ExpHeap::create(10_MB, "LunaKitHeap", parent, 8, sead::Heap::cHeapDirection_Forward, false);
    if (!lkHeap) {
        bootLog("[LunaKit] skipped: LunaKitHeap unavailable\n");
        return false;
    }
    lkHeap->enableLock(true);
    times.heap = timer.lapUs();
    const auto socket = hk::util::lookupSymbol<"_ZN2nn6socket10InitializeEPvmmi">();
    if (sdkEntry130("DisableSocketInit", socket)) {
        nn::nifm::Initialize();
        Logger::instance().init(lkHeap, true);
        if (Logger::instance().isSocketInitialized()) {
            if (sdkEntry130("DisableSocketInit", socket))
                bootLog("[LunaKit] DisableSocketInit %s\n",
                        DisableSocketInit.installAtPtr(socket).failed() ? "skipped: install failed" : "installed");
        } else {
            bootLog("[LunaKit] DisableSocketInit skipped: logger socket inactive\n");
        }
    }

    times.logger = timer.lapUs();
    if (!hk::gfx::ImGuiBackendNvn::instance()->getDevice()) {
        bootLog("[LunaKit] GUI skipped: missing NVN device\n");
        return false;
    }
    imgui::setup(lkHeap);
    times.imgui = timer.lapUs();

    // Same order as 1.0.0: the helpers exist before the collision and
    // execute-list hooks, which read the collision shader from ShaderHelper.
    ExecuteHelper::createInstance(lkHeap);
    ShaderHelper::createInstance(lkHeap);
    bootLog("[LunaKit] collision and execute hooks %s\n",
            lunakit::installCollisionAndExecute130() ? "installed" : "skipped");
    times.helpers = timer.lapUs();

    DevGuiManager::createInstance(lkHeap);
    auto* gui = DevGuiManager::instance();
    gui->init(lkHeap);
    if (!gui->getSaveData()) {
        bootLog("[LunaKit] GUI skipped: registry allocation failed\n");
        return false;
    }
    STAS::createInstance(lkHeap);
    STAS::instance()->setCheckpointScratchParent(imgui::sImGuiHeap);
    GhostManager::createInstance(lkHeap);
    times.gui = timer.lapUs();
    return true;
}

void installClipDraw() {
    const auto add = compat::isV130() ? ObserverCamera::add130 : ObserverCamera::add100;
    const auto site = compat::isV130() ? ObserverCamera::clip130 : ObserverCamera::clip100;
    auto* module = hk::ro::getMainModule();
    const auto text = module->text();
    const auto address = text.start() + site.offset;
    const auto delta = reinterpret_cast<intptr_t>(&ObserverCamera::onClipDraw) - intptr_t(address);
    if (text.size() < site.offset + 4 || text.size() < site.remove + 4 ||
        text.size() < add.call + 4 || text.size() < add.target + 4 ||
        delta < -0x8000000 || delta >= 0x8000000 || (delta & 3)) {
        bootLog("[LunaKit] clip draw skipped: address out of range\n");
        return;
    }
    const auto word = *reinterpret_cast<const uint32_t*>(address);
    if (word != site.original) {
        bootLog("[LunaKit] clip draw skipped at %x: expected %08x got %08x\n",
                site.offset, site.original, word);
        return;
    }
    const auto addBranch = 0x94000000u | (((add.target - add.call) >> 2) & 0x03ffffffu);
    if (*reinterpret_cast<const uint32_t*>(text.start() + add.call) != addBranch) {
        bootLog("[LunaKit] clip draw skipped: unexpected endClipped call\n");
        return;
    }
    ObserverCamera::originalAddDraw = reinterpret_cast<ObserverCamera::RemoveDraw>(text.start() + add.target);
    ObserverCamera::originalRemoveDraw = reinterpret_cast<ObserverCamera::RemoveDraw>(text.start() + site.remove);
    const uint32_t branch = 0x94000000u | (uint32_t(delta / 4) & 0x03ffffffu);
    if (module->writeRo(site.offset, branch).failed())
        bootLog("[LunaKit] clip draw patch failed\n");
}

void installCallHooks(bool stageInitInstalled) {
    bootLog("[LunaKit] first visit exit %s\n", installFirstVisitExit() ? "installed" : "skipped");
    bootLog("[LunaKit] No Damage contacts %s\n", installNoDamageContacts() ? "installed" : "skipped");
    bootLog("[LunaKit] capture Noclip %s\n", installCaptureNoclip() ? "installed" : "skipped");
    bootLog("[LunaKit] ocean wave seed %s\n", installOceanWaveSeed() ? "installed" : "skipped");
    bootLog("[LunaKit] leaf wind %s\n", stageInitInstalled && installLeafWind() ? "installed" : "skipped");
}

void installGui130() {
    InputHelper::initKBM();
    if (!installChecked130({"GameSystem::drawMain", 0x4e29a0, 0xf81e0ff3,
            [] { return hk::util::lookupSymbol<"_ZN10GameSystem8drawMainEv">(); },
            [](uintptr_t p) { return !DrawMainHook.installAtPtr(p).failed(); }}))
        return;
    // L2: use the V130 entry instruction for the trampoline backup.
    if (!installChecked130({"HakoniwaSequence::drawMain", 0x4b5030, 0xd10183ff,
            [] { return hk::util::lookupSymbol<"_ZNK16HakoniwaSequence8drawMainEv">(); },
            [](uintptr_t p) {
                // The minimal V130 registry has no primitive queue.
                if (DevGuiManager::instance()->getPrimitiveQueue())
                    return !UpdateLunaKit.installAtPtr(p).failed();
                return !UpdateLunaKit130.installAtPtr(p).failed();
            }}))
        return;

    // Each feature checks its own original instructions and installs nothing
    // on a mismatch, so one failure leaves the others usable.
    const bool stageInitInstalled = installStageScene130();
    bootLog("[LunaKit] StageScene hooks %s\n", stageInitInstalled ? "installed" : "skipped");
    const bool inputInstalled = STAS::installHooks130();
    bootLog("[LunaKit] TAS hooks %s\n", inputInstalled ? "installed" : "skipped");
    bootLog("[LunaKit] ObserverCamera hooks %s\n", ObserverCamera::install130() ? "installed" : "skipped");
    bootLog("[LunaKit] settings hooks %s\n", installSettingsHooks130() ? "installed" : "skipped");
    installCallHooks(stageInitInstalled);
    bootLog("[LunaKit] KFR trace hooks mask=0x%x\n", lunakit::installKfrTrace130());
    // As on 1.0.0, freecam stacks a second trampoline on drawMain after
    // DrawMainHook, which installGui130 has already placed and verified.
    WindowFreecam::installHooks();
    bootLog("[LunaKit] freecam hook installed\n");
    const bool resetInstalled = installChecked130({"al::Scene::endInit", 0x74cc20, 0xa9be4ff4,
        [] { return hk::util::lookupSymbol<"_ZN2al5Scene7endInitERKNS_13ActorInitInfoE">(); },
        [](uintptr_t p) { return !SceneEndInitHook.installAtPtr(p).failed(); }});
    const bool movementInstalled = installChecked130({"al::Scene::movement", 0x74c900, 0xf81e0ff3,
        [] { return hk::util::lookupSymbol<"_ZN2al5Scene8movementEv">(); },
        [](uintptr_t p) { return !RunTasHookScene.installAtPtr(p).failed(); }});
    if (resetInstalled && movementInstalled) {
        bootLog("[LunaKit] Fall Rescue %s\n", FallRescue::install() ? "installed" : "skipped");
        installClipDraw();
        bootLog("[LunaKit] TAS checkpoint hooks %s\n", STAS::installCheckpointHooks(true) ? "installed" : "skipped");
    }
    if (!inputInstalled || !movementInstalled || !resetInstalled)
        return;
    installChecked130({"HakoniwaSequence::update", 0x4b4e90, 0xf81e0ff3,
        [] { return hk::util::lookupSymbol<"_ZN16HakoniwaSequence6updateEv">(); },
        [](uintptr_t p) { return !RunTasHook.installAtPtr(p).failed(); }});
}

HkTrampoline GameSystemInit130 = [](TrampolineStatic(), GameSystem* system) -> void {
    static bool seen;
    if (__atomic_exchange_n(&seen, true, __ATOMIC_RELAXED)) {
        orig(system);
        return;
    }
    bootLog("[LunaKit] GameSystem::init entered\n");
    installAllocFailedLogger();
    InitTimes times{};
    const bool ready = initCommon130(times);
    closeBootLog();
    BootTimer timer;
    orig(system);
    const auto original = timer.lapUs();
    bootLog("[LunaKit] GameSystem::init original returned\n");
    installAllocFailedLogger();
    if (ready)
        installGui130();
    bootLog("[LunaKit] boot us heap=%lu logger=%lu imgui=%lu helpers=%lu gui=%lu original=%lu guiHooks=%lu logWritesTotal=%lu\n",
            times.heap, times.logger, times.imgui, times.helpers, times.gui, original, timer.lapUs(), bootUs(bootWriteTicks));
    closeBootLog();
};

void installBootHooks130() {
    if (!installChecked130({"GameSystem::init", 0x4e1720, 0xd10303ff,
            [] { return hk::util::lookupSymbol<"_ZN10GameSystem4initEv">(); },
            [](uintptr_t p) { return !GameSystemInit130.installAtPtr(p).failed(); }}))
        return;
    // FileDeviceMgr can be constructed before GameSystem::init.
    installChecked130({"sead::FileDeviceMgr::FileDeviceMgr", 0x943d60, 0xf81d0ff5,
        [] { return hk::util::lookupSymbol<"_ZN4sead13FileDeviceMgrC2Ev">(); },
        [](uintptr_t p) { return !CreateFileDeviceMgr.installAtPtr(p).failed(); }});
    installChecked130({"sead::FileDeviceMgr::findDeviceFromPath", 0x944260, 0xd10243ff,
        [] { return hk::util::lookupSymbol<"_ZNK4sead13FileDeviceMgr18findDeviceFromPathERKNS_14SafeStringBaseIcEEPNS_22BufferedSafeStringBaseIcEE">(); },
        [](uintptr_t p) { return !RedirectFileDevice.installAtPtr(p).failed(); }});
    installChecked130({"al::FileLoader::loadArchiveLocal", 0x6156b0, 0xd102c3ff,
        [] { return hk::util::lookupSymbol<"_ZN2al10FileLoader16loadArchiveLocalERKN4sead14SafeStringBaseIcEEPKcPNS1_10FileDeviceE">(); },
        [](uintptr_t p) { return !FileLoaderLoadArc.installAtPtr(p).failed(); }});
    installChecked130({"al::FileLoader::isExistFile", 0x615620, 0xaa0203e8,
        [] { return hk::util::lookupSymbol<"_ZNK2al10FileLoader11isExistFileERKN4sead14SafeStringBaseIcEEPNS1_10FileDeviceE">(); },
        [](uintptr_t p) { return !FileLoaderIsExistFile.installAtPtr(p).failed(); }});
    installChecked130({"al::FileLoader::isExistArchive", 0x615660, 0xaa0203e8,
        [] { return hk::util::lookupSymbol<"_ZNK2al10FileLoader14isExistArchiveERKN4sead14SafeStringBaseIcEEPNS1_10FileDeviceE">(); },
        [](uintptr_t p) { return !FileLoaderIsExistArchive.installAtPtr(p).failed(); }});
    installChecked130({"sead::system::Print", 0x97b530, 0xa9be4ffc,
        [] { return hk::util::lookupSymbol<"_ZN4sead6system5PrintEPKcz">(); },
        [](uintptr_t p) { return !ReplaceSeadPrint.installAtPtr(p).failed(); }});
    // The backend's window crop callback requires an ImGui context. Check
    // the font before hooking the loader so a missing SD card is safe.
    nn::fs::MountSdCardForDebug("sd");
    if (!FsHelper::isFileExist("sd:/LunaKit/ImGuiData/Font/SFMonoSquare-Regular.otf")) {
        bootLog("[LunaKit] nvnBootstrapLoader skipped: missing ImGui font\n");
        return;
    }
    const auto bootstrap = hk::util::lookupSymbol<"nvnBootstrapLoader">();
    if (sdkEntry130("nvnBootstrapLoader", bootstrap)) {
        hk::gfx::ImGuiBackendNvn::instance()->installHooks(false);
        const auto patched = *reinterpret_cast<const volatile uint32_t*>(bootstrap);
        bootLog("[LunaKit] nvnBootstrapLoader %s\n",
                (patched & 0xfc000000) == 0x14000000 ? "installed" : "failed: no branch");
    }
}
} // namespace

extern "C" void hkMain() {
    STAS::logMailbox();
    switch (compat::detectGameVersion()) {
    case compat::GameVersion::Unknown:
        startBootLog("Unknown");
        bootLog("[LunaKit] hooks skipped: unknown version\n");
        closeBootLog();
        return;
    case compat::GameVersion::V130: {
        BootTimer timer;
        startBootLog("1.3.0");
        const auto logStart = timer.lapUs();
        installBootHooks130();
        bootLog("[LunaKit] boot us logStart=%lu bootHooks=%lu logWritesTotal=%lu\n",
                logStart, timer.lapUs(), bootUs(bootWriteTicks));
        closeBootLog();
        return;
    }
    case compat::GameVersion::V100:
        break;
    }

    GameSystemInit.installAtSym<"_ZN10GameSystem4initEv">();
    DrawMainHook.installAtSym<"_ZN10GameSystem8drawMainEv">();
    ReplaceSeadPrint.installAtSym<"_ZN4sead6system5PrintEPKcz">();

    // RandomGetU32.installAtSym<"_ZN4sead6Random6getU32Ev">();

    // DevGui cheats
    DevGuiHooks::exlInstallDevGuiHooks();  // Located in devgui/DevGuiHooks.cpp
    installCallHooks(true);

    // SD File Redirection
    RedirectFileDevice.installAtSym<"_ZNK4sead13FileDeviceMgr18findDeviceFromPathERKNS_14SafeStringBaseIcEEPNS_22BufferedSafeStringBaseIcEE">();
    FileLoaderLoadArc.installAtSym<"_ZN2al10FileLoader16loadArchiveLocalERKN4sead14SafeStringBaseIcEEPKcPNS1_10FileDeviceE">();
    CreateFileDeviceMgr.installAtSym<"_ZN4sead13FileDeviceMgrC2Ev">();
    FileLoaderIsExistFile.installAtSym<"_ZNK2al10FileLoader11isExistFileERKN4sead14SafeStringBaseIcEEPNS1_10FileDeviceE">();
    FileLoaderIsExistArchive.installAtSym<"_ZNK2al10FileLoader14isExistArchiveERKN4sead14SafeStringBaseIcEEPNS1_10FileDeviceE">();

    // TAS
    RunTasHook.installAtSym<"_ZN16HakoniwaSequence6updateEv">();
    RunTasHookScene.installAtSym<"_ZN2al5Scene8movementEv">();
    SceneEndInitHook.installAtSym<"_ZN2al5Scene7endInitERKNS_13ActorInitInfoE">();
    bootLog("[LunaKit] Fall Rescue %s\n", FallRescue::install() ? "installed" : "skipped");
    STAS::installHooks();
    STAS::installCheckpointHooks(false);

    // Utilities
    WindowFreecam::installHooks();
    ObserverCamera::installCullingHook();
    installClipDraw();

    // Debug Text Writer Drawing
    UpdateLunaKit.installAtSym<"_ZNK16HakoniwaSequence8drawMainEv">();

    hk::gfx::ImGuiBackendNvn::instance()->installHooks(false);
    // hk::gfx::DebugRenderer::instance()->installHooks();
}
