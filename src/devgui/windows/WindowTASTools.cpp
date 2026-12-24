#include "compat/PatchSites.h"
#include "devgui/windows/WindowTASTools.h"

#include "hk/hook/InstrUtil.h"
#include "hk/hook/Trampoline.h"
#include "hk/ro/RoUtil.h"
#include "hk/svc/api.h"
#include "hk/svc/cpu.h"

#include "al/Library/Math/MathUtil.h"
#include "al/Library/Camera/CameraDirector.h"
#include "al/Library/Camera/CameraInputHolder.h"
#include "al/Library/Camera/CameraPoseUpdater.h"
#include "al/Library/Camera/CameraPoser.h"
#include "al/Library/Camera/CameraPoserFlag.h"
#include "al/Library/Camera/CameraTicket.h"
#include "al/Library/Camera/CameraTicketHolder.h"
#include "al/Library/Camera/CameraViewInfo.h"
#include "al/Library/LiveActor/LiveActorKit.h"
#include "al/Library/Memory/HeapUtil.h"

#include "sead/heap/seadHeapMgr.h"

#include "game/Player/PlayerActorHakoniwa.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "camera/ObserverCameraPreflight.h"
#include "camera/ObserverCamera.h"
#include "camera/ObserverCameraClone.h"
#include "camera/ObserverCameraResearch.h"
#include "camera/ObserverCloneRequest.h"
#include "camera/ObserverDrawSite.h"
#include "camera/ObserverDiagnosticLease.h"
#include "camera/ObserverEmptyArrowProbe.h"
#include "camera/ObserverPrivateClone.h"
#include "camera/ObserverPreparedClone.h"
#include "camera/ObserverPrivateColliderCheck.h"
#include "camera/ObserverPrivateCollision.h"
#include "camera/ObserverSceneTraceSite.h"
#include "camera/ObserverSceneTraceFilter.h"
#include "camera/ObserverPhaseTrace.h"
#include "camera/ObserverPhaseTraceSite.h"
#include "camera/ObserverSphereTraceSite.h"
#include "camera/ObserverSyntheticKclProbe.h"
#include "camera/ObserverSyntheticTriangleProbe.h"
#include "devgui/DevGuiHooks.h"
#include "devgui/DevGuiManager.h"
#include "devgui/savedata/DevGuiSaveData.h"
#include "devgui/windows/WindowBase.h"
#include "devgui/windows/WindowFreecam.h"
#include "helpers/ImGuiHelper.h"
#include "helpers/GetHelper.h"
#include "imgui.h"
#include "logger/Logger.hpp"
#include "smo-tas/STAS.h"

WindowTASTools::WindowTASTools(DevGuiManager* parent, const char* winName, bool isActiveByDefault) : WindowBase(parent, winName, isActiveByDefault) {}

namespace {
ObserverCloneRequest sObserverCloneRequest;
ObserverCloneRequest sObserverPrivateCloneRequest;
ObserverCloneRequest sObserverPrivateCollisionCloneRequest;
ObserverPreparedClone sObserverClone;
ObserverPreparedClone sObserverPrivateClone;
ObserverPreparedClone sObserverPrivateCollisionClone;
ObserverCameraResearch::SceneTrace sObserverSceneTrace;
ObserverPhaseTrace sObserverPhaseTrace;
std::atomic<bool> sObserverPhaseHooksReady{false};
std::atomic<bool> sObserverSphereHookReady{false};
using SphereSearchFn = void (*)(void*, const float*, void*, void*, float);
std::atomic<SphereSearchFn> sObserverNativeSphereSearch{nullptr};
hk::hook::HookOneInstr sObserverSphereCallHook;
ObserverDiagnosticLease sObserverDiagnosticLease;
ObserverSceneTraceFilter sObserverSceneTraceFilter;
std::atomic<std::uintptr_t> sObserverDiagnosticTarget{0};
std::atomic<bool> sObserverSceneTraceHooksReady{false};
std::atomic<unsigned> sObserverPrepareCalls{0}, sObserverPrepareMatches{0};
std::atomic<unsigned> sObserverDeleteStateCalls{0}, sObserverDeleteStateMatches{0};

std::uintptr_t currentThreadToken() {
    std::uintptr_t value;
    asm volatile("mrs %0, tpidrro_el0" : "=r"(value));
    return value;
}

const char* sceneTraceEventText(ObserverCameraResearch::SceneTrace::Event event) {
    using Event = ObserverCameraResearch::SceneTrace::Event;
    switch (event) {
    case Event::InitBegin: return "init begin";
    case Event::InitEnd: return "init end";
    case Event::MovementBegin: return "movement begin";
    case Event::MovementEnd: return "movement end";
    case Event::DeleteWorkerBegin: return "Hakoniwa delete begin";
    case Event::E3DeleteBegin: return "E3 delete begin";
    case Event::StageDestructorBegin: return "StageScene destructor begin";
    case Event::DummyAcquire: return "dummy reader acquired";
    case Event::DummyReject: return "dummy reader rejected";
    case Event::DummyRelease: return "dummy reader released";
    case Event::DummyReleaseFailed: return "dummy reader release FAILED";
    case Event::HakoniwaPrepare: return "Hakoniwa prepare entry";
    case Event::HakoniwaDeleteState: return "Hakoniwa delete state entry (before possible worker start)";
    case Event::E3DeleteState: return "E3 delete state entry (before possible worker start)";
    case Event::QuiesceFailed: return "quiesce FAILED";
    case Event::E3SequenceDestructor: return "E3 Sequence destructor entry";
    case Event::HakoniwaSequenceDestructor: return "Hakoniwa Sequence destructor entry";
    case Event::StageNormalDestructor: return "StageScene normal destructor entry";
    case Event::E3DestroyState: return "E3 Destroy state entry";
    case Event::PhaseMovementBegin: return "native movement begin";
    case Event::PhaseMovementEnd: return "native movement end";
    case Event::CameraExecuteBegin: return "camera execute begin";
    case Event::CameraExecuteEnd: return "camera execute end";
    case Event::CollisionExecuteBegin: return "collision execute begin";
    case Event::CollisionExecuteEnd: return "collision execute end";
    case Event::CameraSearchSphere: return "camera native search sphere";
    case Event::CameraSearchResult: return "camera native search result";
    case Event::CameraColliderBegin: return "camera collider update begin";
    case Event::CameraColliderInputB: return "camera collider input B";
    case Event::CameraColliderEnd: return "camera collider update end";
    case Event::CameraPosePosition: return "camera pose position";
    case Event::CameraPoseTarget: return "camera pose target";
    case Event::CameraPoseUp: return "camera pose up";
    case Event::CameraPoseProjection: return "camera projection";
    }
    return "unknown";
}

bool isObserverSceneHeapRange(void* context, const void* address, std::size_t size) {
    auto* heap = static_cast<sead::Heap*>(context);
    const auto start = reinterpret_cast<std::uintptr_t>(address);
    return heap && address && size && start <= UINTPTR_MAX - (size - 1) &&
        heap->isInclude(address) && heap->isInclude(reinterpret_cast<const void*>(start + size - 1));
}
}

bool ObserverCameraResearch::requestCloneTest(const al::Scene* scene) {
    return sObserverCloneRequest.request(scene);
}

bool ObserverCameraResearch::requestPrivateCloneTest(const al::Scene* scene) {
    return sObserverPrivateCloneRequest.request(scene);
}

bool ObserverCameraResearch::requestPrivateCollisionCloneTest(const al::Scene* scene) {
    return sObserverPrivateCollisionCloneRequest.request(scene);
}

void ObserverCameraResearch::resetForScene(al::Scene* scene) {
    sObserverCloneRequest.resetForScene(scene);
    sObserverPrivateCloneRequest.resetForScene(scene);
    sObserverPrivateCollisionCloneRequest.resetForScene(scene);
    sObserverClone.invalidate();
    sObserverPrivateClone.invalidate();
    sObserverPrivateCollisionClone.invalidate();
}

al::CameraTicket* ObserverCameraResearch::getPreparedPrivateCollisionClone(al::Scene* scene) {
    return scene && tryGetScene() == scene && scene->mIsAlive && isInStageScene(scene)
               ? sObserverPrivateCollisionClone.get(scene, sObserverPrivateCollisionCloneRequest) : nullptr;
}

al::CameraTicket* ObserverCameraResearch::getPreparedPrivateClone(al::Scene* scene) {
    return scene && tryGetScene() == scene && scene->mIsAlive && isInStageScene(scene)
               ? sObserverPrivateClone.get(scene, sObserverPrivateCloneRequest) : nullptr;
}

al::CameraTicket* ObserverCameraResearch::getPreparedClone(al::Scene* scene) {
    return scene && tryGetScene() == scene && scene->mIsAlive && isInStageScene(scene)
               ? sObserverClone.get(scene, sObserverCloneRequest) : nullptr;
}

bool ObserverCameraResearch::traceSceneEnabled() { return sObserverSceneTrace.armed(); }

std::uint64_t ObserverCameraResearch::beginPhaseFrame(const void* scene) {
    if (!sObserverPhaseTrace.armed()) return 0;
    auto* tas = STAS::instance();
    const bool running = tas && tas->isRunning();
    const auto frame = running ? tas->getCurFrame() : -1;
    const auto flags = static_cast<std::uint8_t>((running ? 1 : 0) |
        (tas && tas->mIsUseAbsJoystick ? 2 : 0) | (tas && tas->isEndPending() ? 4 : 0));
    const auto total = running ? tas->getFrameCount() : 0;
    return sObserverPhaseTrace.begin(scene, currentThreadToken(), hk::svc::getSystemTick(), frame, flags, total);
}

void ObserverCameraResearch::endPhaseFrame(const void* scene, std::uint64_t frame) {
    if (!frame) return;
    const auto* tas = STAS::instance();
    sObserverPhaseTrace.end(scene, currentThreadToken(), hk::svc::getSystemTick(), frame, tas && tas->isEndPending());
}

static void recordObserverTrace(ObserverCameraResearch::SceneTrace::Event event, const void* scene,
                                bool stopAfter = false, bool quiesceFailed = false,
                                const ObserverDiagnosticLease::Snapshot* captured = nullptr,
                                ObserverDiagnosticLease::QuiesceResult quiesce = ObserverDiagnosticLease::QuiesceResult::None) {
    if (!sObserverSceneTrace.armed() ||
        sObserverDiagnosticTarget.load(std::memory_order_acquire) != reinterpret_cast<std::uintptr_t>(scene))
        return;
    const auto state = captured ? *captured : sObserverDiagnosticLease.snapshot();
    if (!sObserverSceneTraceFilter.accept(event, state.phase, quiesceFailed)) return;
    const auto diagnostic = (std::uint64_t{state.epoch} << 32) |
        (std::uint64_t{static_cast<std::uint32_t>(state.phase)} << 30) | state.readers;
    sObserverSceneTrace.record(event, scene, currentThreadToken(), hk::svc::getSystemTick(), stopAfter,
                               diagnostic, static_cast<std::uint8_t>(quiesce));
}

void ObserverCameraResearch::traceScene(SceneTrace::Event event, const void* scene, bool stopAfter) {
    recordObserverTrace(event, scene, stopAfter);
}

std::uint32_t ObserverCameraResearch::beginDummyReader(const void* scene) {
    if (!traceSceneEnabled() || sObserverDiagnosticTarget.load(std::memory_order_acquire) != reinterpret_cast<std::uintptr_t>(scene))
        return 0;
    const auto state = sObserverDiagnosticLease.snapshot();
    const bool acquired = sObserverDiagnosticLease.tryAcquire(state.epoch);
    traceScene(acquired ? SceneTrace::Event::DummyAcquire : SceneTrace::Event::DummyReject, scene);
    return acquired ? state.epoch : 0;
}

void ObserverCameraResearch::endDummyReader(const void* scene, std::uint32_t epoch) {
    if (!epoch)
        return;
    const bool released = sObserverDiagnosticLease.release(epoch);
    traceScene(released ? SceneTrace::Event::DummyRelease : SceneTrace::Event::DummyReleaseFailed, scene);
}

static void observerQuiesce(const void* scene, ObserverCameraResearch::SceneTrace::Event event) {
    using Trace = ObserverCameraResearch::SceneTrace;
    if (!ObserverCameraResearch::traceSceneEnabled() ||
        sObserverDiagnosticTarget.load(std::memory_order_acquire) != reinterpret_cast<std::uintptr_t>(scene))
        return;
    const auto state = sObserverDiagnosticLease.snapshot();
    ObserverDiagnosticLease::Snapshot observed{};
    const auto result = sObserverDiagnosticLease.tryQuiesceDetailed(state.epoch, observed);
    const bool failed = result == ObserverDiagnosticLease::QuiesceResult::Contended ||
                        result == ObserverDiagnosticLease::QuiesceResult::WrongState;
    if (failed)
        ObserverCameraResearch::traceScene(Trace::Event::QuiesceFailed, scene);
    recordObserverTrace(event, scene, false,
                        failed || result == ObserverDiagnosticLease::QuiesceResult::Succeeded, &observed, result);
}

static bool startObserverTrace(const void* scene) {
    auto state = sObserverDiagnosticLease.snapshot();
    if (state.phase == ObserverDiagnosticLease::Phase::Active) {
        if (!sObserverDiagnosticLease.tryQuiesce(state.epoch)) return false;
        state = sObserverDiagnosticLease.snapshot();
    }
    if (state.phase == ObserverDiagnosticLease::Phase::Quiescing && !sObserverDiagnosticLease.tryRetire(state.epoch))
        return false;
    if (sObserverDiagnosticLease.snapshot().phase != ObserverDiagnosticLease::Phase::Retired)
        return false;
    sObserverSceneTraceFilter.reset();
    sObserverPrepareCalls.store(0, std::memory_order_relaxed);
    sObserverPrepareMatches.store(0, std::memory_order_relaxed);
    sObserverDeleteStateCalls.store(0, std::memory_order_relaxed);
    sObserverDeleteStateMatches.store(0, std::memory_order_relaxed);
    sObserverDiagnosticTarget.store(reinterpret_cast<std::uintptr_t>(scene), std::memory_order_release);
    std::uint32_t epoch = 0;
    if (!sObserverDiagnosticLease.tryStart(epoch)) return false;
    if (sObserverSceneTrace.arm(scene)) return true;
    sObserverDiagnosticLease.tryQuiesce(epoch);
    sObserverDiagnosticLease.tryRetire(epoch);
    return false;
}

static void stopObserverTrace() {
    sObserverSceneTrace.stop();
    const auto state = sObserverDiagnosticLease.snapshot();
    if (state.phase == ObserverDiagnosticLease::Phase::Active)
        sObserverDiagnosticLease.tryQuiesce(state.epoch);
}

void ObserverCameraResearch::runCloneTest(al::Scene* scene) {
    std::uint64_t generation = 0;
    if (!sObserverCloneRequest.consume(scene, &generation))
        return;

    auto* tas = STAS::instance();
    const auto* module = hk::ro::getMainModule();
    if (!tas || tas->isRunning() || !scene || !scene->mIsAlive || tryGetScene() != scene || !isInStageScene(scene) ||
        !module || !module->isVersion("100")) {
        Logger::log("Observer clone test: rejected (scene, TAS state, or game version)\n");
        return;
    }
    auto* manager = DevGuiManager::instance();
    auto* freecam = manager ? manager->getWindow<WindowFreecam>(windowNameFreecam) : nullptr;
    if (!freecam || freecam->mEnabled) {
        Logger::log("Observer clone test: rejected (freecam enabled or unavailable)\n");
        return;
    }
    auto* kit = scene->getLiveActorKit();
    auto* director = kit ? kit->getCameraDirector() : nullptr;
    const auto readiness = checkObserverCameraPreflight(director, true);
    if (readiness != ObserverCameraPreflight::Ready) {
        Logger::log("Observer clone test: preflight rejected (%d)\n", static_cast<int>(readiness));
        return;
    }

    constexpr unsigned char expectedBuildId[] = {0x3c, 0xa1, 0x2d, 0xfa, 0xaf, 0x9c, 0x82, 0xda,
                                                  0x06, 0x4d, 0x16, 0x98, 0xdf, 0x79, 0xcd, 0xa1};
    if (!module->getBuildId() || std::memcmp(module->getBuildId(), expectedBuildId, sizeof(expectedBuildId)) != 0) {
        Logger::log("Observer clone test: game build ID mismatch\n");
        return;
    }

    constexpr size_t createOffset = 0x831860;
    constexpr unsigned char expected[] = {0xff, 0xc3, 0x01, 0xd1, 0xfa, 0x67, 0x02, 0xa9,
                                          0xf8, 0x5f, 0x03, 0xa9, 0xf6, 0x57, 0x04, 0xa9};
    if (module->text().size() < createOffset + sizeof(expected) ||
        std::memcmp(reinterpret_cast<const void*>(module->text().start() + createOffset), expected, sizeof(expected)) != 0) {
        Logger::log("Observer clone test: native function signature mismatch\n");
        return;
    }

    auto* heap = al::getSceneHeap();
    if (!heap || heap->getFreeSize() < 2 * 1024 * 1024 || heap->getMaxAllocatableSize(8) < 128 * 1024) {
        Logger::log("Observer clone test: insufficient scene heap\n");
        return;
    }

    // The unregistered object remains owned by the scene heap until reload.
    // It is never started or updated by this test.
    const auto* originalTicket = director->mPoseUpdaters[0]->mTicket;
    const auto originalPos = director->mPoseUpdaters[0]->mLookAtCamera.mPos;
    const auto originalAt = director->mPoseUpdaters[0]->mLookAtCamera.mAt;
    const auto originalUp = director->mPoseUpdaters[0]->mLookAtCamera.mUp;
    const auto originalMatrix = director->mPoseUpdaters[0]->mLookAtCamera.getMatrix();
    const auto originalCount = director->mTicketHolder->mNumTickets;
    const auto* originalDefault = director->mTicketHolder->mDefaultTicket;
    if (!sObserverCloneRequest.markAttempted(scene, generation)) {
        Logger::log("Observer clone test: rejected (stage changed)\n");
        return;
    }
    sead::ScopedCurrentHeapSetter heapSetter(heap);
    auto create = reinterpret_cast<ObserverNativeCameraCreate>(module->text().start() + createOffset);
    const auto result = createObserverCameraClone(director, true, create);
    const auto after = checkObserverCameraPreflight(director, true);
    const auto& camera = director->mPoseUpdaters[0]->mLookAtCamera;
    const bool primaryUnchanged = director->mPoseUpdaters[0]->mTicket == originalTicket &&
                                  std::memcmp(&camera.mPos, &originalPos, sizeof(originalPos)) == 0 &&
                                  std::memcmp(&camera.mAt, &originalAt, sizeof(originalAt)) == 0 &&
                                  std::memcmp(&camera.mUp, &originalUp, sizeof(originalUp)) == 0 &&
                                  std::memcmp(&camera.getMatrix(), &originalMatrix, sizeof(originalMatrix)) == 0 &&
                                  director->mTicketHolder->mNumTickets == originalCount &&
                                  director->mTicketHolder->mDefaultTicket == originalDefault;
    const bool prepared = result.status == ObserverCameraCloneStatus::Created && result.ticket &&
                          after == ObserverCameraPreflight::Ready && primaryUnchanged &&
                          sObserverClone.publish(scene, result.ticket, generation, sObserverCloneRequest);
    Logger::log("Observer clone test: creation=%d; subsequent preflight=%d; primary pose/registry unchanged=%d; prepared=%d; camera not started\n",
                static_cast<int>(result.status), static_cast<int>(after), primaryUnchanged ? 1 : 0, prepared ? 1 : 0);
}

static void* allocateObserverSceneMemory(void* context, std::size_t size, std::size_t alignment) {
    if (!context || !alignment || alignment > 4096)
        return nullptr;
    return static_cast<sead::Heap*>(context)->tryAlloc(size, static_cast<s32>(alignment));
}

static void logPrivateCloneProgress(ObserverPrivateCloneStage stage) {
    const char* message = nullptr;
    switch (stage) {
    case ObserverPrivateCloneStage::Allocate: message = "Observer private clone stage: allocate\n"; break;
    case ObserverPrivateCloneStage::DirectorCtor: message = "Observer private clone stage: director constructor\n"; break;
    case ObserverPrivateCloneStage::InputHolderCtor: message = "Observer private clone stage: input holder constructor\n"; break;
    case ObserverPrivateCloneStage::InputSetup: message = "Observer private clone stage: input setup\n"; break;
    case ObserverPrivateCloneStage::GetterCheck: message = "Observer private clone stage: input getter check\n"; break;
    case ObserverPrivateCloneStage::CameraCreate: message = "Observer private clone stage: camera creation\n"; break;
    case ObserverPrivateCloneStage::Finished: message = "Observer private clone stage: creation returned\n"; break;
    }
    if (message)
        hk::svc::OutputDebugString(message, std::strlen(message));
}

static void logPrivateCollisionProgress(ObserverPrivateCollisionStage stage) {
    const char* message = nullptr;
    switch (stage) {
    case ObserverPrivateCollisionStage::Allocate: message = "Observer private collision stage: allocate\n"; break;
    case ObserverPrivateCollisionStage::ExecutorCtor: message = "Observer private collision stage: executor constructor\n"; break;
    case ObserverPrivateCollisionStage::CollisionCtor: message = "Observer private collision stage: collision constructor\n"; break;
    case ObserverPrivateCollisionStage::Finished: message = "Observer private collision stage: constructor returned\n"; break;
    }
    if (message)
        hk::svc::OutputDebugString(message, std::strlen(message));
}

static void logEmptyArrowProgress(ObserverEmptyArrowProbe::Step step) {
    const char* message = nullptr;
    switch (step) {
    case ObserverEmptyArrowProbe::Step::Select: message = "Observer empty arrow: select private keeper\n"; break;
    case ObserverEmptyArrowProbe::Step::QueryFirst: message = "Observer empty arrow: first native query\n"; break;
    case ObserverEmptyArrowProbe::Step::QuerySecond: message = "Observer empty arrow: second native query\n"; break;
    case ObserverEmptyArrowProbe::Step::Restore: message = "Observer empty arrow: restore private keeper\n"; break;
    case ObserverEmptyArrowProbe::Step::Finished: message = "Observer empty arrow: probe returned\n"; break;
    }
    if (message) hk::svc::OutputDebugString(message, std::strlen(message));
}

static void logSyntheticTriangleProgress(ObserverSyntheticTriangleProbe::Step step) {
    const char* message = nullptr;
    switch (step) {
    case ObserverSyntheticTriangleProbe::Step::InteriorHit: message = "Observer synthetic triangle: interior hit\n"; break;
    case ObserverSyntheticTriangleProbe::Step::AngledHit: message = "Observer synthetic triangle: angled hit\n"; break;
    case ObserverSyntheticTriangleProbe::Step::OutsideMiss: message = "Observer synthetic triangle: outside miss\n"; break;
    case ObserverSyntheticTriangleProbe::Step::WrongDirectionMiss: message = "Observer synthetic triangle: wrong direction miss\n"; break;
    case ObserverSyntheticTriangleProbe::Step::BackFaceMiss: message = "Observer synthetic triangle: back face miss\n"; break;
    case ObserverSyntheticTriangleProbe::Step::Finished: message = "Observer synthetic triangle: probe returned\n"; break;
    }
    if (message) hk::svc::OutputDebugString(message, std::strlen(message));
}

static void logSyntheticKclProgress(ObserverSyntheticKclProbe::Step step) {
    const char* message = nullptr;
    switch (step) {
    case ObserverSyntheticKclProbe::Step::Hit: message = "Observer synthetic KCL: hit and ring write\n"; break;
    case ObserverSyntheticKclProbe::Step::OutsideMiss: message = "Observer synthetic KCL: outside miss\n"; break;
    case ObserverSyntheticKclProbe::Step::ZeroDelta: message = "Observer synthetic KCL: zero delta\n"; break;
    case ObserverSyntheticKclProbe::Step::Finished: message = "Observer synthetic KCL: probe returned\n"; break;
    }
    if (message) hk::svc::OutputDebugString(message, std::strlen(message));
}

void ObserverCameraResearch::runPrivateCloneTest(al::Scene* scene) {
    std::uint64_t generation = 0;
    if (!sObserverPrivateCloneRequest.consume(scene, &generation))
        return;

    auto* tas = STAS::instance();
    const auto* module = hk::ro::getMainModule();
    if (!tas || tas->isRunning() || !scene || !scene->mIsAlive || tryGetScene() != scene || !isInStageScene(scene) ||
        !module || !module->isVersion("100")) {
        Logger::log("Observer private clone test: rejected (scene, TAS state, or game version)\n");
        return;
    }
    auto* manager = DevGuiManager::instance();
    auto* freecam = manager ? manager->getWindow<WindowFreecam>(windowNameFreecam) : nullptr;
    if (!freecam || freecam->mEnabled) {
        Logger::log("Observer private clone test: rejected (freecam enabled or unavailable)\n");
        return;
    }
    auto* kit = scene->getLiveActorKit();
    auto* director = kit ? kit->getCameraDirector() : nullptr;
    const auto readiness = checkObserverCameraPreflight(director, true);
    if (readiness != ObserverCameraPreflight::Ready) {
        Logger::log("Observer private clone test: preflight rejected (%d)\n", static_cast<int>(readiness));
        return;
    }

    ObserverPrivateNativeFunctions native;
    const auto text = module->text();
    const auto nativeStatus = resolveObserverPrivateNative(module->getBuildId(), 16, true,
        reinterpret_cast<const std::uint8_t*>(text.start()), text.size(), native);
    if (nativeStatus != ObserverPrivateNativeStatus::Ready) {
        Logger::log("Observer private clone test: native code rejected (%d)\n", static_cast<int>(nativeStatus));
        return;
    }
    auto* heap = al::getSceneHeap();
    if (!heap || heap->getFreeSize() < 2 * 1024 * 1024 || heap->getMaxAllocatableSize(8) < 128 * 1024) {
        Logger::log("Observer private clone test: insufficient scene heap\n");
        return;
    }

    auto* originalHolder = director->mInputHolder;
    auto* originalSceneInfo = director->mPoserSceneInfo;
    const auto* originalDefaultInput = originalHolder->mDefaultInput;
    const auto originalInput0 = ObserverPrivateInput::slotBits(*originalHolder, 0);
    const auto originalInput1 = ObserverPrivateInput::slotBits(*originalHolder, 1);
    const auto* originalTicket = director->mPoseUpdaters[0]->mTicket;
    const auto originalPos = director->mPoseUpdaters[0]->mLookAtCamera.mPos;
    const auto originalAt = director->mPoseUpdaters[0]->mLookAtCamera.mAt;
    const auto originalUp = director->mPoseUpdaters[0]->mLookAtCamera.mUp;
    const auto originalMatrix = director->mPoseUpdaters[0]->mLookAtCamera.getMatrix();
    const auto originalCount = director->mTicketHolder->mNumTickets;
    const auto* originalDefaultTicket = director->mTicketHolder->mDefaultTicket;

    if (!sObserverPrivateCloneRequest.markAttempted(scene, generation)) {
        Logger::log("Observer private clone test: rejected (stage changed)\n");
        return;
    }
    sead::ScopedCurrentHeapSetter heapSetter(heap);
    const auto result = createObserverPrivateClone(director, native, allocateObserverSceneMemory, heap, logPrivateCloneProgress);
    const auto after = checkObserverCameraPreflight(director, true);
    const auto& camera = director->mPoseUpdaters[0]->mLookAtCamera;
    const bool primaryUnchanged = after == ObserverCameraPreflight::Ready && director->mInputHolder == originalHolder &&
        director->mPoserSceneInfo == originalSceneInfo && originalHolder->mDefaultInput == originalDefaultInput &&
        ObserverPrivateInput::slotBits(*originalHolder, 0) == originalInput0 &&
        ObserverPrivateInput::slotBits(*originalHolder, 1) == originalInput1 &&
        director->mPoseUpdaters[0]->mTicket == originalTicket &&
        std::memcmp(&camera.mPos, &originalPos, sizeof(originalPos)) == 0 &&
        std::memcmp(&camera.mAt, &originalAt, sizeof(originalAt)) == 0 &&
        std::memcmp(&camera.mUp, &originalUp, sizeof(originalUp)) == 0 &&
        std::memcmp(&camera.getMatrix(), &originalMatrix, sizeof(originalMatrix)) == 0 &&
        director->mTicketHolder->mNumTickets == originalCount &&
        director->mTicketHolder->mDefaultTicket == originalDefaultTicket;
    const bool prepared = result.status == ObserverPrivateCloneStatus::Created && result.ticket && primaryUnchanged &&
        sObserverPrivateClone.publish(scene, result.ticket, generation, sObserverPrivateCloneRequest);
    Logger::log("Observer private clone test: creation=%d; input=%d; clone=%d; subsequent preflight=%d; primary unchanged=%d; prepared=%d; camera not started\n",
                static_cast<int>(result.status), static_cast<int>(result.inputStatus), static_cast<int>(result.cloneStatus),
                static_cast<int>(after), primaryUnchanged ? 1 : 0, prepared ? 1 : 0);
}

void ObserverCameraResearch::runPrivateCollisionCloneTest(al::Scene* scene) {
    std::uint64_t generation = 0;
    if (!sObserverPrivateCollisionCloneRequest.consume(scene, &generation))
        return;

    auto* tas = STAS::instance();
    const auto* module = hk::ro::getMainModule();
    if (!tas || tas->isRunning() || !scene || !scene->mIsAlive || tryGetScene() != scene || !isInStageScene(scene) ||
        !module || !module->isVersion("100")) {
        Logger::log("Observer collision clone test: rejected (scene, TAS state, or game version)\n");
        return;
    }
    // The owned synthetic triangle does not use the game's camera, scene
    // geometry or collision state. Run it even if clone preflight rejects the
    // current camera type, so that unrelated unsupported cameras don't hide a
    // useful native hit/miss result.
    const auto text = module->text();
    const auto* code = reinterpret_cast<const std::uint8_t*>(text.start());
    const auto rodata = module->rodata();
    const auto triangleNative = ObserverSyntheticTriangleProbe::resolve(module->getBuildId(), true, code, text.size(),
        reinterpret_cast<const std::uint8_t*>(rodata.start()), rodata.size());
    const auto triangleStatus = ObserverSyntheticTriangleProbe::run(triangleNative, logSyntheticTriangleProgress);
    Logger::log("Observer synthetic triangle result: status=%d\n", static_cast<int>(triangleStatus));
    auto* manager = DevGuiManager::instance();
    const auto kclNative = ObserverSyntheticKclProbe::resolve(module->getBuildId(), true, code, text.size(),
        reinterpret_cast<const std::uint8_t*>(rodata.start()), rodata.size());
    auto kclStatus = ObserverSyntheticKclProbe::Status::NativeMismatch;
    auto* diagnosticHeap = manager ? manager->getHeap() : nullptr;
    if (kclNative && diagnosticHeap) {
        int owner = 0;
        if (void* storage = diagnosticHeap->tryAlloc(sizeof(ObserverArrowScratch), alignof(ObserverArrowScratch))) {
            auto* scratch = ::new (storage) ObserverArrowScratch(&owner);
            kclStatus = ObserverSyntheticKclProbe::run(kclNative, *scratch, &owner, logSyntheticKclProgress);
            scratch->~ObserverArrowScratch();
            diagnosticHeap->free(storage);
        } else {
            kclStatus = ObserverSyntheticKclProbe::Status::AllocationFailed;
        }
    } else if (kclNative) {
        kclStatus = ObserverSyntheticKclProbe::Status::AllocationFailed;
    }
    Logger::log("Observer synthetic KCL result: status=%d\n", static_cast<int>(kclStatus));
    auto* freecam = manager ? manager->getWindow<WindowFreecam>(windowNameFreecam) : nullptr;
    if (!freecam || freecam->mEnabled) {
        Logger::log("Observer collision clone test: rejected (freecam enabled or unavailable)\n");
        return;
    }
    auto* kit = scene->getLiveActorKit();
    auto* director = kit ? kit->getCameraDirector() : nullptr;
    const auto readiness = checkObserverCameraPreflight(director, true);
    if (readiness != ObserverCameraPreflight::Ready) {
        Logger::log("Observer collision clone test: preflight rejected (%d)\n", static_cast<int>(readiness));
        return;
    }
    auto* originalCollision = director->mPoserSceneInfo->collisionDirector;
    if (!originalCollision || !originalCollision->mActivePartsKeeper || !originalCollision->mRootOctree ||
        !originalCollision->mCollisionPartsKeeperPtrArray || !originalCollision->mStrikeArrowHitInfos ||
        !originalCollision->mStrikeSphereHitInfos || !originalCollision->mStrikeDiskHitInfos) {
        Logger::log("Observer collision clone test: collision state unavailable\n");
        return;
    }

    ObserverPrivateNativeFunctions cameraNative;
    ObserverPrivateCollisionNativeFunctions collisionNative;
    const auto cameraNativeStatus = resolveObserverPrivateNative(module->getBuildId(), 16, true, code, text.size(), cameraNative);
    const auto collisionNativeStatus = ObserverPrivateCollisionNative::resolve(module->getBuildId(), 16, true, code, text.size(), collisionNative);
    if (cameraNativeStatus != ObserverPrivateNativeStatus::Ready || collisionNativeStatus != ObserverPrivateCollisionNativeStatus::Ready) {
        Logger::log("Observer collision clone test: native code rejected (camera=%d; collision=%d)\n",
                    static_cast<int>(cameraNativeStatus), static_cast<int>(collisionNativeStatus));
        return;
    }
    auto* heap = al::getSceneHeap();
    if (!heap || heap->getFreeSize() < 3 * 1024 * 1024 || heap->getMaxAllocatableSize(8) < 128 * 1024) {
        Logger::log("Observer collision clone test: insufficient scene heap\n");
        return;
    }

    auto* originalHolder = director->mInputHolder;
    auto* originalSceneInfo = director->mPoserSceneInfo;
    const auto* originalDefaultInput = originalHolder->mDefaultInput;
    const auto originalInput0 = ObserverPrivateInput::slotBits(*originalHolder, 0);
    const auto originalInput1 = ObserverPrivateInput::slotBits(*originalHolder, 1);
    const auto* originalTicket = director->mPoseUpdaters[0]->mTicket;
    const auto originalPos = director->mPoseUpdaters[0]->mLookAtCamera.mPos;
    const auto originalAt = director->mPoseUpdaters[0]->mLookAtCamera.mAt;
    const auto originalUp = director->mPoseUpdaters[0]->mLookAtCamera.mUp;
    const auto originalMatrix = director->mPoseUpdaters[0]->mLookAtCamera.getMatrix();
    const auto originalCount = director->mTicketHolder->mNumTickets;
    const auto* originalDefaultTicket = director->mTicketHolder->mDefaultTicket;
    const auto* originalActive = originalCollision->mActivePartsKeeper;
    const auto* originalRoot = originalCollision->mRootOctree;
    const auto* originalParts = originalCollision->mCollisionPartsKeeperPtrArray;
    const auto* originalPartsFilter = originalCollision->mCollisionPartsFilterBase;
    const auto* originalTriangleFilter = originalCollision->mTriangleFilterBase;
    const auto* originalArrow = originalCollision->mStrikeArrowHitInfos;
    const auto* originalSphere = originalCollision->mStrikeSphereHitInfos;
    const auto* originalDisk = originalCollision->mStrikeDiskHitInfos;

    if (!sObserverPrivateCollisionCloneRequest.markAttempted(scene, generation)) {
        Logger::log("Observer collision clone test: rejected (stage changed)\n");
        return;
    }
    sead::ScopedCurrentHeapSetter heapSetter(heap);
    const auto collision = createObserverPrivateCollision(originalCollision, collisionNative,
        allocateObserverSceneMemory, heap, logPrivateCollisionProgress);
    auto arrowStatus = ObserverEmptyArrowProbe::Status::MissingData;
    if (collision.status == ObserverPrivateCollisionStatus::Created) {
        ObserverEmptyArrowProbe::Functions arrowNative;
        if (!ObserverEmptyArrowProbe::resolve(module->getBuildId(), true, code, text.size(), arrowNative)) {
            arrowStatus = ObserverEmptyArrowProbe::Status::NativeMismatch;
        } else if (void* storage = heap->tryAlloc(sizeof(ObserverArrowScratch), alignof(ObserverArrowScratch))) {
            auto* scratch = ::new (storage) ObserverArrowScratch(collision.collision->mStrikeArrowHitInfos);
            arrowStatus = ObserverEmptyArrowProbe::run(originalCollision, collision.collision, arrowNative, *scratch,
                reinterpret_cast<std::uintptr_t>(code) + 0x1ddc618,
                reinterpret_cast<std::uintptr_t>(code) + 0x84b798, isObserverSceneHeapRange, heap, logEmptyArrowProgress);
            scratch->~ObserverArrowScratch();
            heap->free(storage);
        } else {
            arrowStatus = ObserverEmptyArrowProbe::Status::AllocationFailed;
        }
    }
    ObserverPrivateCloneResult clone;
    if (collision.status == ObserverPrivateCollisionStatus::Created && arrowStatus != ObserverEmptyArrowProbe::Status::RestoreFailed)
        clone = createObserverPrivateClone(director, cameraNative, allocateObserverSceneMemory, heap,
                                           logPrivateCloneProgress, collision.collision);
    auto colliderStatus = ObserverPrivateColliderStatus::MissingData;
    if (clone.status == ObserverPrivateCloneStatus::Created && clone.ticket)
        colliderStatus = checkObserverPrivateCollider(clone.ticket->mPoser, collision.collision,
            reinterpret_cast<std::uintptr_t>(code), isObserverSceneHeapRange, heap);
    const auto after = checkObserverCameraPreflight(director, true);
    const auto& camera = director->mPoseUpdaters[0]->mLookAtCamera;
    const bool primaryUnchanged = after == ObserverCameraPreflight::Ready && director->mInputHolder == originalHolder &&
        director->mPoserSceneInfo == originalSceneInfo && originalSceneInfo->collisionDirector == originalCollision &&
        originalHolder->mDefaultInput == originalDefaultInput &&
        ObserverPrivateInput::slotBits(*originalHolder, 0) == originalInput0 &&
        ObserverPrivateInput::slotBits(*originalHolder, 1) == originalInput1 &&
        director->mPoseUpdaters[0]->mTicket == originalTicket &&
        std::memcmp(&camera.mPos, &originalPos, sizeof(originalPos)) == 0 &&
        std::memcmp(&camera.mAt, &originalAt, sizeof(originalAt)) == 0 &&
        std::memcmp(&camera.mUp, &originalUp, sizeof(originalUp)) == 0 &&
        std::memcmp(&camera.getMatrix(), &originalMatrix, sizeof(originalMatrix)) == 0 &&
        director->mTicketHolder->mNumTickets == originalCount &&
        director->mTicketHolder->mDefaultTicket == originalDefaultTicket &&
        originalCollision->mActivePartsKeeper == originalActive && originalCollision->mRootOctree == originalRoot &&
        originalCollision->mCollisionPartsKeeperPtrArray == originalParts &&
        originalCollision->mCollisionPartsFilterBase == originalPartsFilter &&
        originalCollision->mTriangleFilterBase == originalTriangleFilter &&
        originalCollision->mStrikeArrowHitInfos == originalArrow && originalCollision->mStrikeSphereHitInfos == originalSphere &&
        originalCollision->mStrikeDiskHitInfos == originalDisk;
    const bool prepared = collision.status == ObserverPrivateCollisionStatus::Created &&
        clone.status == ObserverPrivateCloneStatus::Created && clone.ticket && primaryUnchanged &&
        colliderStatus == ObserverPrivateColliderStatus::Matched && arrowStatus == ObserverEmptyArrowProbe::Status::Passed &&
        triangleStatus == ObserverSyntheticTriangleProbe::Status::Passed &&
        kclStatus == ObserverSyntheticKclProbe::Status::Passed &&
        sObserverPrivateCollisionClone.publish(scene, clone.ticket, generation, sObserverPrivateCollisionCloneRequest);
    Logger::log("Observer collision clone test: collision=%d; empty arrow=%d; synthetic triangle=%d; synthetic KCL=%d; clone=%d; input=%d; camera=%d; collider=%d; subsequent preflight=%d; primary unchanged=%d; prepared=%d; no world geometry or camera start\n",
                static_cast<int>(collision.status), static_cast<int>(arrowStatus), static_cast<int>(triangleStatus), static_cast<int>(kclStatus), static_cast<int>(clone.status), static_cast<int>(clone.inputStatus),
                static_cast<int>(clone.cloneStatus), static_cast<int>(colliderStatus), static_cast<int>(after), primaryUnchanged ? 1 : 0, prepared ? 1 : 0);
}

static const char* observerPreflightText(ObserverCameraPreflight status) {
    switch (status) {
    case ObserverCameraPreflight::Ready: return "ready for further investigation";
    case ObserverCameraPreflight::UnsupportedBuild: return "unsupported game version";
    case ObserverCameraPreflight::DirectorUnavailable: return "camera director unavailable";
    case ObserverCameraPreflight::ViewUnavailable: return "camera view unavailable";
    case ObserverCameraPreflight::ViewInUse: return "second camera view in use";
    case ObserverCameraPreflight::SharedSwitcher: return "camera switch data is shared";
    case ObserverCameraPreflight::InputUnavailable: return "camera input unavailable";
    case ObserverCameraPreflight::InputInUse: return "second camera input in use";
    case ObserverCameraPreflight::CameraUnavailable: return "main camera unavailable";
    case ObserverCameraPreflight::UnsupportedCamera: return "current camera type unsupported";
    case ObserverCameraPreflight::CollisionUnavailable: return "camera collision unavailable";
    case ObserverCameraPreflight::InvalidPriority: return "invalid camera priority";
    case ObserverCameraPreflight::MissingResources: return "camera resources unavailable";
    case ObserverCameraPreflight::TargetUnavailable: return "camera target unavailable";
    case ObserverCameraPreflight::TargetMismatch: return "camera views have different targets";
    case ObserverCameraPreflight::RequestQueueUnavailable: return "camera request queue unavailable";
    case ObserverCameraPreflight::RequestQueueInUse: return "camera request queue in use";
    }
    return "unknown";
}

// Read-only signature check. The hypothetical target is the callsite itself;
// an actual future hook must separately check its own branch reachability.
static ObserverDrawSiteStatus checkNativeDrawCode(const hk::ro::RoModule* module) {
    if (!module)
        return ObserverDrawSiteStatus::MissingData;
    const auto text = module->text();
    if (text.start() > UINTPTR_MAX - ObserverDrawSite::callOffset)
        return ObserverDrawSiteStatus::BranchOutOfRange;
    return ObserverDrawSite::check(module->getBuildId(), 16,
                                   reinterpret_cast<const std::uint8_t*>(text.start()), text.size(),
                                   text.start() + ObserverDrawSite::callOffset);
}

static const char* nativeDrawCodeText(ObserverDrawSiteStatus status) {
    switch (status) {
    case ObserverDrawSiteStatus::Ready: return "matched";
    case ObserverDrawSiteStatus::MissingData: return "module or build ID unavailable";
    case ObserverDrawSiteStatus::BuildMismatch: return "unsupported game build";
    case ObserverDrawSiteStatus::TextTooSmall: return "game code unavailable";
    case ObserverDrawSiteStatus::DrawCodeMismatch: return "stage draw code differs";
    case ObserverDrawSiteStatus::NativeFunctionMismatch: return "native camera helper code differs";
    case ObserverDrawSiteStatus::BranchOutOfRange: return "invalid game code address";
    }
    return "unknown";
}

// Read-only research information. Never call camera updates or keep these
// pointers after the UI frame; the scene owns the entire camera graph.
static void drawCameraDiagnostics(const al::CameraDirector* director) {
    if (!director) {
        ImGui::TextUnformatted("Camera is unavailable in the current scene.");
        return;
    }

    const int count = director->mCountCameraPoseUpdaters;
    ImGui::Text("View slots: %d", count);
    const auto* inputs = director->mInputHolder;
    ImGui::Text("Input slots: %d", inputs ? inputs->mInputsSize : 0);
    if (!director->mPoseUpdaters || count < 1 || count > 16) {
        ImGui::TextUnformatted("Camera view information is unavailable.");
        return;
    }

    const auto* first = director->mPoseUpdaters[0];
    const auto* firstPoser = first && first->mTicket ? first->mTicket->mPoser : nullptr;
    for (int i = 0; i < count; ++i) {
        const auto* view = director->mPoseUpdaters[i];
        if (!view) {
            ImGui::Text("View %d: unavailable", i);
            continue;
        }
        const auto* ticket = view->mTicket;
        const auto* poser = ticket ? ticket->mPoser : nullptr;
        const char* name = poser && poser->mPoserName ? poser->mPoserName : "none";
        ImGui::Text("View %d: %s", i, name);
        ImGui::Text("  Valid: %s | Ticket priority: %d | Switcher: %s",
                    view->mViewInfo && view->mViewInfo->isValid ? "yes" : "no", ticket ? ticket->mPriority : -1,
                    view->mSwitcher ? "yes" : "no");
        if (poser && poser->mPoserFlag)
            ImGui::Text("  Collision disabled flag: %s", poser->mPoserFlag->isInvalidCollider ? "yes" : "no");
        if (i > 0 && poser && firstPoser)
            ImGui::Text("  Shares poser with view 0: %s", poser == firstPoser ? "yes" : "no");
        if (inputs && inputs->mInputs && i < inputs->mInputsSize)
            ImGui::Text("  Input: %s", inputs->mInputs[i] ? "view-specific" : inputs->mDefaultInput ? "default" : "unavailable");
    }
}

bool WindowTASTools::tryUpdateWinDisplay() {
    if (!WindowBase::tryUpdateWinDisplay())
        return false;

    ImGui::Combo("Wiggler Pattern", &mCurPattern, patterns, hk::util::arraySize(patterns));

    // ImGui::Text("Current Pattern: %s", patterns[mCurPattern]);
    // ImGui::Text("Current Pattern ID: %d", mCurPattern);
    auto* tas = STAS::instance();
    if (!tas)
        return false;

    ImGui::Checkbox("Absolute Joystick", &tas->mIsUseAbsJoystick);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Can be toggled using L-Stick while a TAS is running");

    ImGui::Checkbox("Teleport Through Walls", &tas->mIsTeleportThroughWalls);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("/tp ignores walls between the old and new position.\nOff: same motion as before");

    ImGui::PushItemWidth(100);
    u32 speed = tas->userSpeed();
    if (ImGuiHelper::SliderUInt("TAS Speed Mult", &speed, 1, 10))
        tas->setUserSpeed(speed);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Breaks some cutscenes if multiple of 5");
    ImGui::PopItemWidth();

    ImGui::PushItemWidth(250);
    ImGuiHelper::DragUInt("Speed Until Frame", &tas->mSpeedupFrame, 1, 0, INT32_MAX);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Stops the speedup at the given frame");
    ImGui::PopItemWidth();

    bool observerEnabled = ObserverCamera::enabled();
    if (ImGui::Checkbox("Observer camera", &observerEnabled)) {
        ObserverCamera::setEnabled(observerEnabled);
        mParent->getSaveData()->queueSaveWrite();
    }
    bool observerTasOnly = ObserverCamera::tasOnly();
    if (ImGui::Checkbox("Only while a TAS is running", &observerTasOnly)) {
        ObserverCamera::setTasOnly(observerTasOnly);
        mParent->getSaveData()->queueSaveWrite();
    }
    bool observerStatusOnScreen = ObserverCamera::statusOnScreen();
    if (ImGui::Checkbox("Show status on screen", &observerStatusOnScreen)) {
        ObserverCamera::setStatusOnScreen(observerStatusOnScreen);
        mParent->getSaveData()->queueSaveWrite();
    }
    ImGui::TextUnformatted(ObserverCamera::statusText());
    float observerSensitivity = ObserverCamera::sensitivity();
    if (ImGui::SliderFloat("Sensitivity", &observerSensitivity, .25f, 2.f)) {
        ObserverCamera::setSensitivity(observerSensitivity);
        mParent->getSaveData()->queueSaveWrite();
    }

    if (ImGui::CollapsingHeader("Observer camera diagnostics")) {
        bool frameLog = ObserverCamera::frameLogEnabled();
        if (ImGui::Checkbox("Per-frame camera log", &frameLog))
            ObserverCamera::setFrameLogEnabled(frameLog);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Writes OBSERVER_TESTB / OBSERVER_VIEW to the debug log every frame.\nNeeded for scripts/collect_observer_testb.sh.");
        auto* scene = tryGetScene();
        const auto* kit = scene ? scene->getLiveActorKit() : nullptr;
        const auto* director = kit ? kit->getCameraDirector() : nullptr;
        drawCameraDiagnostics(director);
        const auto* mainModule = hk::ro::getMainModule();
        const auto readiness = checkObserverCameraPreflight(director, mainModule && mainModule->isVersion("100"));
        const char* readinessText = observerPreflightText(readiness);
        ImGui::Text("Observer check: %s", readinessText);
        if (ImGui::Button("Write camera check to log"))
            Logger::log("Observer camera check: %s\n", readinessText);
        if (ImGui::Button("Check native draw code"))
            Logger::log("Observer native draw code: %s (read-only; future hook reachability not checked)\n",
                        nativeDrawCodeText(checkNativeDrawCode(mainModule)));
        ImGui::TextWrapped("Experimental: creates one inactive camera per stage, released on stage reload.");
        if (ImGui::Button("Test inactive camera creation")) {
            if (tas->isRunning())
                Logger::log("Observer clone test: not queued (TAS running)\n");
            else if (readiness != ObserverCameraPreflight::Ready)
                Logger::log("Observer clone test: not queued (preflight: %s)\n", readinessText);
            else if (!ObserverCameraResearch::requestCloneTest(scene))
                Logger::log("Observer clone test: not queued (scene unavailable or already attempted)\n");
            else
                Logger::log("Observer clone test: queued\n");
        }
        ImGui::TextWrapped("Experimental: creates a second inactive camera with private input; not started or displayed.");
        if (ImGui::Button("Test private input camera creation")) {
            if (tas->isRunning())
                Logger::log("Observer private clone test: not queued (TAS running)\n");
            else if (readiness != ObserverCameraPreflight::Ready)
                Logger::log("Observer private clone test: not queued (preflight: %s)\n", readinessText);
            else if (!ObserverCameraResearch::requestPrivateCloneTest(scene))
                Logger::log("Observer private clone test: not queued (scene unavailable or already attempted)\n");
            else
                Logger::log("Observer private clone test: queued\n");
        }
        ImGui::TextWrapped("Experimental: tests private queries and synthetic triangle/KCL; no world geometry or camera start.");
        if (ImGui::Button("Test private collision camera creation")) {
            if (tas->isRunning())
                Logger::log("Observer collision clone test: not queued (TAS running)\n");
            else if (!ObserverCameraResearch::requestPrivateCollisionCloneTest(scene))
                Logger::log("Observer collision clone test: not queued (scene unavailable or already attempted)\n");
            else
                Logger::log("Observer collision clone test: queued\n");
        }
        ImGui::Separator();
        ImGui::TextWrapped("Teardown trace: records update, dummy readers and stage deletion order. "
                           "After moving, stop the trace before writing it to the log.");
        const auto trace = sObserverSceneTrace.snapshot();
        const bool traceHooksReady = sObserverSceneTraceHooksReady.load(std::memory_order_acquire);
        ImGui::BeginDisabled(!traceHooksReady || !scene || !isInStageScene(scene) || tas->isRunning() || trace.armed || sObserverPhaseTrace.armed());
        if (ImGui::Button("Start teardown trace") && !startObserverTrace(scene))
            Logger::log("Observer teardown trace: cannot start (previous readers or state transition pending)\n");
        ImGui::EndDisabled();
        if (!traceHooksReady)
            ImGui::TextUnformatted("Trace unavailable: game build or hook installation did not match.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!trace.armed);
        if (ImGui::Button("Stop teardown trace"))
            stopObserverTrace();
        ImGui::EndDisabled();
        ImGui::Text("Trace %s: session %llu, total events %llu, total dropped %llu",
                    trace.armed ? "recording" : "stopped", static_cast<unsigned long long>(trace.session),
                    static_cast<unsigned long long>(trace.next), static_cast<unsigned long long>(trace.dropped));
        if (ImGui::Button("Write teardown trace to log")) {
            using Trace = ObserverCameraResearch::SceneTrace;
            const auto latest = sObserverSceneTrace.snapshot();
            const auto first = latest.next > Trace::capacity() ? latest.next - Trace::capacity() : 0;
            const auto frequency = hk::svc::getSystemTickFrequency();
            std::uint64_t baseTick = 0;
            std::uint64_t unread = 0;
            Logger::log("Observer teardown trace: session %llu, events %llu, dropped %llu, writers %u, %s\n",
                        static_cast<unsigned long long>(latest.session), static_cast<unsigned long long>(latest.next),
                        static_cast<unsigned long long>(latest.dropped), latest.writers,
                        latest.armed ? "recording" : "stopped");
            Logger::log("  repetitive records suppressed %llu\n",
                        static_cast<unsigned long long>(sObserverSceneTraceFilter.suppressed()));
            Logger::log("  Nerve entry calls/matches: prepare %u/%u, delete %u/%u\n",
                        sObserverPrepareCalls.load(std::memory_order_relaxed),
                        sObserverPrepareMatches.load(std::memory_order_relaxed),
                        sObserverDeleteStateCalls.load(std::memory_order_relaxed),
                        sObserverDeleteStateMatches.load(std::memory_order_relaxed));
            for (auto sequence = first; sequence < latest.next; ++sequence) {
                Trace::Record record;
                if (!sObserverSceneTrace.read(sequence, latest.session, record)) {
                    ++unread;
                    continue;
                }
                if (!baseTick)
                    baseTick = record.tick;
                const bool earlier = record.tick < baseTick;
                const auto delta = earlier ? baseTick - record.tick : record.tick - baseTick;
                const auto micros = frequency ? (delta / frequency) * 1000000 + (delta % frequency) * 1000000 / frequency : 0;
                const auto epoch = static_cast<unsigned>(record.diagnostic >> 32);
                const auto phase = static_cast<unsigned>((record.diagnostic >> 30) & 3);
                const auto readers = static_cast<unsigned>(record.diagnostic & 0x3fffffff);
                Logger::log("  #%llu %s%lluus thread %llx scene %llx epoch %u phase %u readers %u quiesce %u %s\n", static_cast<unsigned long long>(sequence),
                            earlier ? "-" : "+", static_cast<unsigned long long>(micros), static_cast<unsigned long long>(record.thread),
                            static_cast<unsigned long long>(record.scene), epoch, phase, readers,
                            static_cast<unsigned>(record.quiesce), sceneTraceEventText(record.event));
            }
            if (unread)
                Logger::log("  %llu records unavailable (overwritten, busy or from an older session)\n",
                            static_cast<unsigned long long>(unread));
        }
        ImGui::Separator();
        ImGui::TextWrapped("Phase trace: records native camera and collision execution inside a stage update. "
                           "Stops automatically at TAS end; otherwise stop before writing to the log.");
        const auto phase = sObserverPhaseTrace.snapshot();
        const bool phaseReady = sObserverPhaseHooksReady.load(std::memory_order_acquire);
        ImGui::BeginDisabled(!phaseReady || !scene || !isInStageScene(scene) || tas->isRunning() ||
                             phase.trace.armed || trace.armed);
        if (ImGui::Button("Start phase trace") && !sObserverPhaseTrace.arm(scene))
            Logger::log("Observer phase trace: cannot start (previous update still active)\n");
        ImGui::EndDisabled();
        if (!phaseReady) ImGui::TextUnformatted("Phase trace unavailable: game build or hooks did not match.");
        if (!sObserverSphereHookReady.load(std::memory_order_acquire))
            ImGui::TextUnformatted("Native search sphere trace unavailable.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!phase.trace.armed);
        if (ImGui::Button("Stop phase trace")) sObserverPhaseTrace.stop();
        ImGui::EndDisabled();
        if (ImGui::Button("Write phase trace to log")) {
            const auto latest = sObserverPhaseTrace.snapshot();
            const auto count = latest.trace.next - latest.first;
            const auto overwritten = count > ObserverPhaseTrace::Trace::capacity() ? count - ObserverPhaseTrace::Trace::capacity() : 0;
            const auto first = latest.first + overwritten;
            const auto frequency = hk::svc::getSystemTickFrequency();
            std::uint64_t baseTick = 0, unread = 0;
            Logger::log("Observer phase trace: session %llu events %llu overwritten %llu dropped %llu writers %u skipped updates %llu outside events %llu %s\n",
                        static_cast<unsigned long long>(latest.trace.session), static_cast<unsigned long long>(count),
                        static_cast<unsigned long long>(overwritten),
                        static_cast<unsigned long long>(latest.trace.dropped - latest.droppedAtStart), latest.trace.writers,
                        static_cast<unsigned long long>(latest.skippedFrames), static_cast<unsigned long long>(latest.outsideCalls),
                        latest.trace.armed ? "recording" : "stopped");
            for (auto sequence = first; sequence < latest.trace.next; ++sequence) {
                ObserverPhaseTrace::Trace::Record record;
                if (!sObserverPhaseTrace.read(sequence, latest.trace.session, record)) { ++unread; continue; }
                if (!baseTick) baseTick = record.tick;
                const bool earlier = record.tick < baseTick;
                const auto delta = earlier ? baseTick - record.tick : record.tick - baseTick;
                const auto micros = frequency ? (delta / frequency) * 1000000 + (delta % frequency) * 1000000 / frequency : 0;
                if (record.event == ObserverPhaseTrace::Event::PhaseMovementBegin) {
                    std::int64_t tasFrame = -1;
                    std::memcpy(&tasFrame, &record.diagnostic, sizeof(tasFrame));
                    Logger::log("  #%llu frame %llu %s%lluus thread %llx scene %llx native movement begin tas_frame %lld tas_flags %u tas_total %u\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                earlier ? "-" : "+", static_cast<unsigned long long>(micros),
                                static_cast<unsigned long long>(record.thread), static_cast<unsigned long long>(record.scene),
                                static_cast<long long>(tasFrame), static_cast<unsigned>(record.quiesce), record.values[0]);
                }
                else if (record.event == ObserverPhaseTrace::Event::CameraPoseProjection)
                    Logger::log("  #%llu frame %llu %s%lluus thread %llx scene %llx director %llx camera projection bits %08x %08x %08x %08x main %u\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                earlier ? "-" : "+", static_cast<unsigned long long>(micros),
                                static_cast<unsigned long long>(record.thread), static_cast<unsigned long long>(record.scene),
                                static_cast<unsigned long long>(record.object), record.values[0], record.values[1],
                                record.values[2], record.values[3], static_cast<unsigned>(record.quiesce));
                else if (record.event == ObserverPhaseTrace::Event::CameraPosePosition ||
                         record.event == ObserverPhaseTrace::Event::CameraPoseTarget ||
                         record.event == ObserverPhaseTrace::Event::CameraPoseUp)
                    Logger::log("  #%llu frame %llu %s%lluus thread %llx scene %llx director %llx %s bits %08x %08x %08x main %u\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                earlier ? "-" : "+", static_cast<unsigned long long>(micros),
                                static_cast<unsigned long long>(record.thread), static_cast<unsigned long long>(record.scene),
                                static_cast<unsigned long long>(record.object), sceneTraceEventText(record.event),
                                record.values[0], record.values[1], record.values[2], record.values[3]);
                else if (record.event == ObserverPhaseTrace::Event::CameraSearchSphere)
                    Logger::log("  #%llu frame %llu search %llu %s%lluus thread %llx scene %llx collision-user %llx sphere-bits %08x %08x %08x radius-bits %08x\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                static_cast<unsigned long long>(record.correlation),
                                earlier ? "-" : "+", static_cast<unsigned long long>(micros),
                                static_cast<unsigned long long>(record.thread), static_cast<unsigned long long>(record.scene),
                                static_cast<unsigned long long>(record.object), record.values[0], record.values[1], record.values[2], record.values[3]);
                else if (record.event == ObserverPhaseTrace::Event::CameraSearchResult)
                    Logger::log("  #%llu frame %llu search %llu %s%lluus thread %llx scene %llx collision-user %llx candidates %u capacity %u\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                static_cast<unsigned long long>(record.correlation),
                                earlier ? "-" : "+", static_cast<unsigned long long>(micros),
                                static_cast<unsigned long long>(record.thread), static_cast<unsigned long long>(record.scene),
                                static_cast<unsigned long long>(record.object), record.values[0], record.values[1]);
                else if (record.event == ObserverPhaseTrace::Event::CameraColliderBegin ||
                         record.event == ObserverPhaseTrace::Event::CameraColliderInputB)
                    Logger::log("  #%llu frame %llu update %llu %s%lluus thread %llx scene %llx collider %llx %s bits %08x %08x %08x flag %u\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                static_cast<unsigned long long>(record.correlation), earlier ? "-" : "+",
                                static_cast<unsigned long long>(micros), static_cast<unsigned long long>(record.thread),
                                static_cast<unsigned long long>(record.scene), static_cast<unsigned long long>(record.object),
                                sceneTraceEventText(record.event), record.values[0], record.values[1], record.values[2], record.values[3]);
                else if (record.event == ObserverPhaseTrace::Event::CameraColliderEnd)
                    Logger::log("  #%llu frame %llu update %llu %s%lluus thread %llx scene %llx collider %llx %s\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                static_cast<unsigned long long>(record.correlation), earlier ? "-" : "+",
                                static_cast<unsigned long long>(micros), static_cast<unsigned long long>(record.thread),
                                static_cast<unsigned long long>(record.scene), static_cast<unsigned long long>(record.object),
                                sceneTraceEventText(record.event));
                else
                    Logger::log("  #%llu frame %llu %s%lluus thread %llx scene %llx director %llx %s\n",
                                static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(record.frame),
                                earlier ? "-" : "+", static_cast<unsigned long long>(micros),
                                static_cast<unsigned long long>(record.thread), static_cast<unsigned long long>(record.scene),
                                static_cast<unsigned long long>(record.object), sceneTraceEventText(record.event));
            }
            if (unread) Logger::log("  %llu records unavailable (busy or session changed)\n", static_cast<unsigned long long>(unread));
        }
    }
    return true;
}

void WindowTASTools::updateCurrentPattern() {
    for (int i = 0; i < 23; ++i) {
        if (strcmp(mSelectedPattern, patterns[i]) == 0) {
            mCurPattern = i;
            return;
        }
    }
    // If not found, default to Random
    mCurPattern = Random;
}

bool isPatternReverse() {
    WindowTASTools* tools = DevGuiManager::instance()->getWindow<WindowTASTools>("TAS Tools");
    bool b = al::isHalfProbability();
    if (tools && tools->mCurPattern != 0)
        b = tools->mPatternEntries[tools->mCurPattern - 1].reverse;
    return b;
}

int getMofumofuTarget(int a) {
    WindowTASTools* tools = DevGuiManager::instance()->getWindow<WindowTASTools>("TAS Tools");
    int r = al::getRandom(a);
    if (tools && tools->mCurPattern != 0)
        r = tools->mPatternEntries[tools->mCurPattern - 1].target;
    return r;
}

HkTrampoline getPlayerViewMtxHook = [](TrampolineStatic(), PlayerActorHakoniwa* player) -> const sead::Matrix34f& {
    LK_SCOPE(getPlayerViewMtxHook);
    if (STAS::instance() && STAS::instance()->mIsUseAbsJoystick)
        return sead::Matrix34f::ident;
    else
        return *player->getViewMtx();
};

// Teardown trace hooks read only the scene pointer field of the live deleter and never touch the scene.
auto observerHakoniwaDeleteSceneCallback = [](TrampolineStatic(), void* state) -> void {
    LK_SCOPE(observerHakoniwaDeleteSceneCallback);
    if (state && ObserverCameraResearch::traceSceneEnabled())
        observerQuiesce(*reinterpret_cast<void* const*>(static_cast<char*>(state) + 0x20),
                        ObserverCameraResearch::SceneTrace::Event::DeleteWorkerBegin);
    orig(state);
};
HkTrampoline observerHakoniwaDeleteSceneHook = observerHakoniwaDeleteSceneCallback;

auto observerE3DeleteSceneCallback = [](TrampolineStatic(), void* sequence) -> bool {
    LK_SCOPE(observerE3DeleteSceneCallback);
    if (sequence && ObserverCameraResearch::traceSceneEnabled())
        observerQuiesce(*reinterpret_cast<void* const*>(static_cast<char*>(sequence) + 0xb0),
                        ObserverCameraResearch::SceneTrace::Event::E3DeleteBegin);
    return orig(sequence);
};
HkTrampoline observerE3DeleteSceneHook = observerE3DeleteSceneCallback;

auto observerStageSceneDeleteCallback = [](TrampolineStatic(), void* scene) -> void {
    LK_SCOPE(observerStageSceneDeleteCallback);
    observerQuiesce(scene, ObserverCameraResearch::SceneTrace::Event::StageDestructorBegin);
    orig(scene);
};
HkTrampoline observerStageSceneDeleteHook = observerStageSceneDeleteCallback;

auto observerHakoniwaPrepareCallback = [](TrampolineStatic(), void* nerve, void* keeper) -> void {
    LK_SCOPE(observerHakoniwaPrepareCallback);
    if (keeper && ObserverCameraResearch::traceSceneEnabled()) {
        sObserverPrepareCalls.fetch_add(1, std::memory_order_relaxed);
        void* state = *reinterpret_cast<void* const*>(keeper);
        if (state) {
            const void* scene = *reinterpret_cast<void* const*>(static_cast<char*>(state) + 0x20);
            if (sObserverDiagnosticTarget.load(std::memory_order_acquire) == reinterpret_cast<std::uintptr_t>(scene))
                sObserverPrepareMatches.fetch_add(1, std::memory_order_relaxed);
            observerQuiesce(scene, ObserverCameraResearch::SceneTrace::Event::HakoniwaPrepare);
        }
    }
    orig(nerve, keeper);
};
HkTrampoline observerHakoniwaPrepareHook = observerHakoniwaPrepareCallback;

auto observerHakoniwaDeleteStateCallback = [](TrampolineStatic(), void* nerve, void* keeper) -> void {
    LK_SCOPE(observerHakoniwaDeleteStateCallback);
    if (keeper && ObserverCameraResearch::traceSceneEnabled()) {
        sObserverDeleteStateCalls.fetch_add(1, std::memory_order_relaxed);
        void* state = *reinterpret_cast<void* const*>(keeper);
        if (state) {
            const void* scene = *reinterpret_cast<void* const*>(static_cast<char*>(state) + 0x20);
            if (sObserverDiagnosticTarget.load(std::memory_order_acquire) == reinterpret_cast<std::uintptr_t>(scene))
                sObserverDeleteStateMatches.fetch_add(1, std::memory_order_relaxed);
            observerQuiesce(scene, ObserverCameraResearch::SceneTrace::Event::HakoniwaDeleteState);
        }
    }
    orig(nerve, keeper);
};
HkTrampoline observerHakoniwaDeleteStateHook = observerHakoniwaDeleteStateCallback;

auto observerE3DeleteStateCallback = [](TrampolineStatic(), void* sequence) -> bool {
    LK_SCOPE(observerE3DeleteStateCallback);
    if (sequence && ObserverCameraResearch::traceSceneEnabled())
        observerQuiesce(*reinterpret_cast<void* const*>(static_cast<char*>(sequence) + 0xb0),
                        ObserverCameraResearch::SceneTrace::Event::E3DeleteState);
    return orig(sequence);
};
HkTrampoline observerE3DeleteStateHook = observerE3DeleteStateCallback;

auto observerE3SequenceDestructorCallback = [](TrampolineStatic(), void* sequence) -> void {
    LK_SCOPE(observerE3SequenceDestructorCallback);
    if (sequence && ObserverCameraResearch::traceSceneEnabled())
        observerQuiesce(*reinterpret_cast<void* const*>(static_cast<char*>(sequence) + 0xb0),
                        ObserverCameraResearch::SceneTrace::Event::E3SequenceDestructor);
    orig(sequence);
};
HkTrampoline observerE3SequenceDestructorHook = observerE3SequenceDestructorCallback;

auto observerHakoniwaSequenceDestructorCallback = [](TrampolineStatic(), void* sequence) -> void {
    LK_SCOPE(observerHakoniwaSequenceDestructorCallback);
    if (sequence && ObserverCameraResearch::traceSceneEnabled())
        observerQuiesce(*reinterpret_cast<void* const*>(static_cast<char*>(sequence) + 0xb0),
                        ObserverCameraResearch::SceneTrace::Event::HakoniwaSequenceDestructor);
    orig(sequence);
};
HkTrampoline observerHakoniwaSequenceDestructorHook = observerHakoniwaSequenceDestructorCallback;

auto observerStageNormalDestructorCallback = [](TrampolineStatic(), void* scene) -> void {
    LK_SCOPE(observerStageNormalDestructorCallback);
    observerQuiesce(scene, ObserverCameraResearch::SceneTrace::Event::StageNormalDestructor);
    orig(scene);
};
HkTrampoline observerStageNormalDestructorHook = observerStageNormalDestructorCallback;

auto observerE3DestroyStateCallback = [](TrampolineStatic(), void* sequence) -> void {
    LK_SCOPE(observerE3DestroyStateCallback);
    if (sequence && ObserverCameraResearch::traceSceneEnabled())
        observerQuiesce(*reinterpret_cast<void* const*>(static_cast<char*>(sequence) + 0xb0),
                        ObserverCameraResearch::SceneTrace::Event::E3DestroyState);
    orig(sequence);
};
HkTrampoline observerE3DestroyStateHook = observerE3DestroyStateCallback;

auto observerCameraExecuteCallback = [](TrampolineStatic(), void* director) -> void {
    LK_SCOPE(observerCameraExecuteCallback);
    if (sObserverPhaseTrace.armed()) {
        const auto thread = currentThreadToken();
        sObserverPhaseTrace.director(ObserverPhaseTrace::Event::CameraExecuteBegin, director, thread, hk::svc::getSystemTick());
        if (sObserverPhaseTrace.observing(thread) && director) {
            static_assert(__builtin_offsetof(al::CameraDirector, mCountCameraPoseUpdaters) == 0x08);
            static_assert(__builtin_offsetof(al::CameraDirector, mPoseUpdaters) == 0x20);
            static_assert(__builtin_offsetof(al::CameraPoseUpdater, mIsMainView) == 0x38);
            static_assert(__builtin_offsetof(al::CameraPoseUpdater, mLookAtCamera) == 0x40);
            static_assert(__builtin_offsetof(al::CameraPoseUpdater, mNearClipDistance) == 0xb8);
            static_assert(__builtin_offsetof(al::CameraPoseUpdater, mFarClipDistance) == 0xbc);
            static_assert(__builtin_offsetof(al::CameraPoseUpdater, mAspect) == 0xc0);
            static_assert(__builtin_offsetof(al::CameraPoseUpdater, mFovyDegree) == 0xc4);
            static_assert(__builtin_offsetof(sead::LookAtCamera, mPos) == 0x38);
            static_assert(__builtin_offsetof(sead::LookAtCamera, mAt) == 0x44);
            static_assert(__builtin_offsetof(sead::LookAtCamera, mUp) == 0x50);
            const auto* native = static_cast<const al::CameraDirector*>(director);
            if (native->mCountCameraPoseUpdaters > 0 && native->mCountCameraPoseUpdaters <= 2 && native->mPoseUpdaters) {
                const auto* updater = native->mPoseUpdaters[0];
                if (updater) {
                    static_assert(sizeof(sead::Vector3f) == 3 * sizeof(float));
                    const auto& camera = updater->mLookAtCamera;
                    sObserverPhaseTrace.cameraPose(director, &camera.mPos, &camera.mAt, &camera.mUp,
                                                   &updater->mNearClipDistance, &updater->mFarClipDistance,
                                                   &updater->mAspect, &updater->mFovyDegree,
                                                   updater->mIsMainView, thread, hk::svc::getSystemTick());
                }
            }
        }
    }
    orig(director);
    if (sObserverPhaseTrace.armed())
        sObserverPhaseTrace.director(ObserverPhaseTrace::Event::CameraExecuteEnd, director, currentThreadToken(), hk::svc::getSystemTick());
};
HkTrampoline observerCameraExecuteHook = observerCameraExecuteCallback;

auto observerCollisionExecuteCallback = [](TrampolineStatic(), void* director) -> void {
    LK_SCOPE(observerCollisionExecuteCallback);
    if (sObserverPhaseTrace.armed())
        sObserverPhaseTrace.director(ObserverPhaseTrace::Event::CollisionExecuteBegin, director, currentThreadToken(), hk::svc::getSystemTick());
    orig(director);
    if (sObserverPhaseTrace.armed())
        sObserverPhaseTrace.director(ObserverPhaseTrace::Event::CollisionExecuteEnd, director, currentThreadToken(), hk::svc::getSystemTick());
};
HkTrampoline observerCollisionExecuteHook = observerCollisionExecuteCallback;

auto observerCameraColliderCallback = [](TrampolineStatic(), void* collider, const float* a,
                                         const float* b, const float* axis) -> void {
    LK_SCOPE(observerCameraColliderCallback);
    std::uint64_t update = 0;
    if (sObserverPhaseTrace.armed())
        update = sObserverPhaseTrace.colliderBegin(collider, a, b, currentThreadToken(), hk::svc::getSystemTick());
    orig(collider, a, b, axis);
    if (update)
        sObserverPhaseTrace.colliderEnd(collider, currentThreadToken(), hk::svc::getSystemTick(), update);
};
HkTrampoline observerCameraColliderHook = observerCameraColliderCallback;

// ABI at this verified native BL: x0..x3 are the four pointers and s0 is
// the radius. Center is native caller stack memory, copied only during the call.
static void observerNativeSphereSearch(void* user, const float* center, void* callback, void* context, float radius) {
    std::uint64_t search = 0;
    if (sObserverPhaseTrace.armed())
        search = sObserverPhaseTrace.sphere(user, center, radius, currentThreadToken(), hk::svc::getSystemTick());
    const auto original = sObserverNativeSphereSearch.load(std::memory_order_acquire);
    original(user, center, callback, context, radius);
    if (search)
        sObserverPhaseTrace.sphereResult(user, currentThreadToken(), hk::svc::getSystemTick(), search);
}

static void installObserverSphereTraceHook() {
    if (!sObserverPhaseHooksReady.load(std::memory_order_acquire)) return;
    const auto* module = hk::ro::getMainModule();
    if (!module) return;
    const auto code = module->text();
    const auto target = reinterpret_cast<std::uintptr_t>(&observerNativeSphereSearch);
    using ColliderCallback = decltype(observerCameraColliderCallback);
    const auto updateHook = reinterpret_cast<std::uintptr_t>(&hk::hook::detail::TrampolineFunc<ColliderCallback>::invoke);
    const auto updateTrampoline = reinterpret_cast<std::uintptr_t>(&hk::hook::detail::TrampolineStaticBackup<ColliderCallback>::orig);
    const auto status = ObserverSphereTraceSite::check(module->getBuildId(), 16, module->isVersion("100"),
        reinterpret_cast<const std::uint8_t*>(code.start()), code.size(), target, updateHook, updateTrampoline);
    if (status != ObserverSphereTraceSite::Status::Ready) {
        Logger::log("Observer sphere trace disabled: site check %d\n", static_cast<int>(status));
        return;
    }
    sObserverNativeSphereSearch.store(reinterpret_cast<SphereSearchFn>(code.start() + ObserverSphereTraceSite::callee),
                                      std::memory_order_release);
    const auto instruction = hk::hook::makeBL(code.start() + ObserverSphereTraceSite::call, target);
    if (sObserverSphereCallHook.installAtOffset(module, ObserverSphereTraceSite::call, instruction).failed()) {
        Logger::log("Observer sphere trace: call hook installation failed\n");
        return;
    }
    if (observerCameraColliderHook.installAtOffset(module, ObserverSphereTraceSite::caller).failed()) {
        Logger::log("Observer sphere trace: collider hook installation failed\n");
        if (sObserverSphereCallHook.uninstall().failed())
            Logger::log("Observer sphere trace: call hook rollback failed\n");
        return;
    }
    sObserverSphereHookReady.store(true, std::memory_order_release);
}

template <typename Callback>
static ObserverSceneTraceSite::Target observerTraceTarget() {
    using hk::hook::detail::TrampolineFunc;
    using hk::hook::detail::TrampolineStaticBackup;
    return {reinterpret_cast<std::uintptr_t>(&TrampolineFunc<Callback>::invoke),
            reinterpret_cast<std::uintptr_t>(&TrampolineStaticBackup<Callback>::orig)};
}

static void installObserverPhaseTraceHooks() {
    const auto* module = hk::ro::getMainModule();
    if (!module) return;
    const auto code = module->text();
    const auto data = module->data();
    if (data.start() < code.start()) return;
    const auto camera = observerTraceTarget<decltype(observerCameraExecuteCallback)>();
    const auto collision = observerTraceTarget<decltype(observerCollisionExecuteCallback)>();
    const ObserverPhaseTraceSite::Target targets[] = {{camera.hook, camera.trampoline},
                                                     {collision.hook, collision.trampoline}};
    const auto status = ObserverPhaseTraceSite::check(module->getBuildId(), 16, module->isVersion("100"),
        reinterpret_cast<const std::uint8_t*>(code.start()), code.size(),
        reinterpret_cast<const std::uint8_t*>(data.start()), data.size(), data.start() - code.start(), targets);
    if (status != ObserverPhaseTraceSite::Status::Ready) {
        Logger::log("Observer phase trace disabled: site check %d\n", static_cast<int>(status));
        return;
    }
    if (observerCameraExecuteHook.installAtOffset(module, ObserverPhaseTraceSite::sites[0].offset).failed()) {
        Logger::log("Observer phase trace: camera hook installation failed\n");
        return;
    }
    if (observerCollisionExecuteHook.installAtOffset(module, ObserverPhaseTraceSite::sites[1].offset).failed()) {
        Logger::log("Observer phase trace: collision hook installation failed\n");
        if (observerCameraExecuteHook.uninstall().failed())
            Logger::log("Observer phase trace: camera hook rollback failed\n");
        return;
    }
    sObserverPhaseHooksReady.store(true, std::memory_order_release);
}

static void installObserverSceneTraceHooks() {
    const auto* module = hk::ro::getMainModule();
    if (!module)
        return;
    const auto code = module->text();
    const ObserverSceneTraceSite::Target targets[] = {
        observerTraceTarget<decltype(observerHakoniwaDeleteSceneCallback)>(),
        observerTraceTarget<decltype(observerE3DeleteSceneCallback)>(),
        observerTraceTarget<decltype(observerStageSceneDeleteCallback)>(),
        observerTraceTarget<decltype(observerHakoniwaPrepareCallback)>(),
        observerTraceTarget<decltype(observerHakoniwaDeleteStateCallback)>(),
        observerTraceTarget<decltype(observerE3DeleteStateCallback)>(),
        observerTraceTarget<decltype(observerE3SequenceDestructorCallback)>(),
        observerTraceTarget<decltype(observerHakoniwaSequenceDestructorCallback)>(),
        observerTraceTarget<decltype(observerStageNormalDestructorCallback)>(),
        observerTraceTarget<decltype(observerE3DestroyStateCallback)>(),
    };
    const auto status = ObserverSceneTraceSite::check(module->getBuildId(), 16, module->isVersion("100"),
        reinterpret_cast<const std::uint8_t*>(code.start()), code.size(), targets);
    if (status != ObserverSceneTraceSite::Status::Ready) {
        Logger::log("Observer teardown trace disabled: site check %d\n", static_cast<int>(status));
        return;
    }
    const auto data = module->data();
    if (data.start() < code.start() || !ObserverSceneTraceSite::checkNerveDispatch(
            reinterpret_cast<const std::uint8_t*>(data.start()), data.size(),
            data.start() - code.start(), code.start())) {
        Logger::log("Observer teardown trace disabled: Nerve dispatch mismatch\n");
        return;
    }
    unsigned installed = 0;
    auto install = [&](auto& hook, std::size_t index) {
        if (hook.installAtOffset(module, ObserverSceneTraceSite::sites[index].offset).failed()) {
            Logger::log("Observer teardown trace: hook %u installation failed\n", static_cast<unsigned>(index));
            return false;
        }
        ++installed;
        return true;
    };
    if (install(observerHakoniwaDeleteSceneHook, 0) && install(observerE3DeleteSceneHook, 1) &&
        install(observerStageSceneDeleteHook, 2) && install(observerHakoniwaPrepareHook, 3) &&
        install(observerHakoniwaDeleteStateHook, 4) && install(observerE3DeleteStateHook, 5) &&
        install(observerE3SequenceDestructorHook, 6) && install(observerHakoniwaSequenceDestructorHook, 7) &&
        install(observerStageNormalDestructorHook, 8) && install(observerE3DestroyStateHook, 9)) {
        sObserverSceneTraceHooksReady.store(true, std::memory_order_release);
        return;
    }
    bool rollbackFailed = false;
    if (installed > 9) rollbackFailed |= observerE3DestroyStateHook.uninstall().failed();
    if (installed > 8) rollbackFailed |= observerStageNormalDestructorHook.uninstall().failed();
    if (installed > 7) rollbackFailed |= observerHakoniwaSequenceDestructorHook.uninstall().failed();
    if (installed > 6) rollbackFailed |= observerE3SequenceDestructorHook.uninstall().failed();
    if (installed > 5) rollbackFailed |= observerE3DeleteStateHook.uninstall().failed();
    if (installed > 4) rollbackFailed |= observerHakoniwaDeleteStateHook.uninstall().failed();
    if (installed > 3) rollbackFailed |= observerHakoniwaPrepareHook.uninstall().failed();
    if (installed > 2) rollbackFailed |= observerStageSceneDeleteHook.uninstall().failed();
    if (installed > 1) rollbackFailed |= observerE3DeleteSceneHook.uninstall().failed();
    if (installed > 0) rollbackFailed |= observerHakoniwaDeleteSceneHook.uninstall().failed();
    if (rollbackFailed) Logger::log("Observer teardown trace: hook rollback failed\n");
}

void DevGuiHooks::setupTasHooks() {
    if (compat::isV130())
        return; // Installed together with STAS::installHooks130().
    Logger::log("Setting up TAS Tools hooks\n");
    hk::hook::writeBranchLinkAtSym<"$isPatternReverseHook">(isPatternReverse);
    hk::hook::writeBranchLinkAtSym<"$getMofumofuTargetHook">(getMofumofuTarget);
    getPlayerViewMtxHook.installAtSym<"_ZN14PlayerFunction16getPlayerViewMtxEPKN2al9LiveActorE">();
    installObserverSceneTraceHooks();
    installObserverPhaseTraceHooks();
    installObserverSphereTraceHook();
}

// Shown for two seconds after each status change, also while the menu is closed.
void WindowTASTools::drawObserverStatus() {
    const char* status = ObserverCamera::statusText();
    const double now = ImGui::GetTime();
    // The first status after boot is the baseline, not a change.
    if (!mLastObserverStatus) {
        mLastObserverStatus = status;
    } else if (status != mLastObserverStatus) {
        mLastObserverStatus = status;
        mObserverStatusUntil = now + 2.0;
    }
    if (!ObserverCamera::enabled() || !ObserverCamera::statusOnScreen() || now >= mObserverStatusUntil)
        return;
    char text[128];
    std::snprintf(text, sizeof(text), "Observer: %s", status);
    const auto size = ImGui::CalcTextSize(text);
    const ImVec2 pos(32, 32);
    auto* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled({pos.x - 12, pos.y - 8}, {pos.x + size.x + 12, pos.y + size.y + 8}, IM_COL32(20, 20, 20, 220), 6);
    draw->AddText(pos, IM_COL32(255, 255, 255, 255), text);
}

// Keep both BL backups for rollback if a later hook fails.
bool installTasTools130() {
    static hk::hook::HookOneInstr calls[2];
    const auto* module = hk::ro::getMainModule();
    const uintptr_t targets[] = {reinterpret_cast<uintptr_t>(&isPatternReverse), reinterpret_cast<uintptr_t>(&getMofumofuTarget)};
    unsigned installed = 0;
    for (; installed < 2; ++installed) {
        const auto offset = compat::patchSites[38 - 2 + installed].offset130;
        const auto pc = module->text().start() + offset;
        const auto delta = targets[installed] - pc;
        if ((delta & 3) || delta + 0x8000000u >= 0x10000000u ||
            calls[installed].installAtOffset(module, offset, hk::hook::makeBL(pc, targets[installed])).failed())
            break;
    }
    if (installed == 2 && !getPlayerViewMtxHook.installAtOffset(module, compat::patchSites[40 - 2].offset130).failed())
        return true;
    while (installed)
        calls[--installed].uninstall();
    return false;
}
