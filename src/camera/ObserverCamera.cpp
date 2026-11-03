#include "camera/ObserverCamera.h"
#include "camera/ObserverArrowPool.h"
#include "camera/ObserverCloneRegistry.h"
#include "camera/ObserverNativeCameraNames.h"
#include "camera/ObserverPrivateClone.h"
#include "camera/ObserverPrivateView.h"
#include "al/Library/Camera/CameraDirector.h"
#include "al/Library/Camera/CameraPoseUpdater.h"
#include "al/Library/Camera/CameraPoser.h"
#include "al/Library/Camera/CameraTicket.h"
#include "al/Library/Camera/CameraStartInfo.h"
#include "al/Library/Camera/CameraTargetHolder.h"
#include "al/Library/Camera/CameraInputHolder.h"
#include "al/Library/Camera/SimpleCameraInput.h"
#include "camera/ObserverDrawMailbox.h"
#include "camera/ObserverFollow.h"
#include "camera/ObserverPhysicalInput.h"
#include "al/Library/Collision/CollisionDirector.h"
#include "al/Library/Collision/CollisionPartsKeeperUtil.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/LiveActor/LiveActorKit.h"
#include "al/Library/Nerve/NerveUtil.h"
#include "al/Library/Memory/HeapUtil.h"
#include "sead/heap/seadHeapMgr.h"
#include "devgui/DevGuiManager.h"
#include "devgui/windows/WindowFreecam.h"
#include "game/Util/PlayerUtil.h"
#include "game/Util/DemoUtil.h"
#include "helpers/GetHelper.h"
#include "hk/ro/RoUtil.h"
#include "hk/svc/api.h"
#include "logger/Logger.hpp"
#include "smo-tas/STAS.h"
#include <atomic>
#include <cstring>
#include <cstdio>

namespace ObserverCamera {
namespace {
enum class Status { Off, Following, Scene, Camera, Player, Freecam, Collision, Paused, Demo, Waiting };
std::atomic<bool> sEnabled{false};
std::atomic<float> sSensitivity{1.f};
std::atomic<Status> sStatus{Status::Off};
std::atomic<std::uint64_t> sEpoch{1};
std::atomic<std::uint64_t> sSceneEpoch{1};
ObserverDrawMailbox sMailbox;
ObserverFollow::State sFollow;
ObserverFollow::ReadyGate sReady;
ObserverCameraInput sInput;
std::uint64_t sStateEpoch = 0, sSequence = 0;
std::uint64_t sCloneSceneEpoch = 0;
struct NativeCloneState { ObserverPrivateCloneResult clone{}; ObserverPrivateView view{}; bool started = false; };
ObserverCloneRegistry<NativeCloneState> sClones;
bool sCloneLimitReported = false;
std::uintptr_t sNativeActiveTicket = 0;
std::atomic_flag sCollisionBusy = ATOMIC_FLAG_INIT;
std::atomic_flag sUpdateBusy = ATOMIC_FLAG_INIT;
alignas(16) unsigned char sPoolBackup[0x15000];
alignas(16) unsigned char sRingBackup[0x3018];
unsigned sRestoreMismatches = 0;
bool sReported = false;
const char* sArrowFailure = nullptr;
char sLastPoser[256] = {};

long long tasFrame() {
    auto* tas = STAS::instance();
    return tas && tas->isRunning() ? static_cast<long long>(tas->getCurFrame()) : -1;
}
void output(const char* line) { hk::svc::OutputDebugString(line, std::strlen(line)); }
ObserverCameraPreflight nativeClonePreflight(const al::CameraDirector* director, bool version100) {
    if (!version100) return ObserverCameraPreflight::UnsupportedBuild;
    if (!director) return ObserverCameraPreflight::DirectorUnavailable;
    if (!director->mPoseUpdaters || director->mCountCameraPoseUpdaters < 1 || !director->mPoseUpdaters[0])
        return ObserverCameraPreflight::ViewUnavailable;
    const auto* ticket = director->mPoseUpdaters[0]->mTicket;
    const auto* poser = ticket ? ticket->mPoser : nullptr;
    if (!ticket || !ticket->mTicketId || !poser || !poser->mPoserFlag) return ObserverCameraPreflight::CameraUnavailable;
    if (!isObserverNativeCameraSupported(poser->mPoserName)) return ObserverCameraPreflight::UnsupportedCamera;
    if (ticket->mPriority < 0 || ticket->mPriority >= 13) return ObserverCameraPreflight::InvalidPriority;
    if (!director->mPoserFactory || !director->mPoserSceneInfo || !director->mInputHolder || !director->mCameraResourceHolder ||
        poser->mSceneInfo != director->mPoserSceneInfo || director->mPoserSceneInfo->inputHolder != director->mInputHolder ||
        !director->mPoserSceneInfo->collisionDirector)
        return ObserverCameraPreflight::MissingResources;
    return ObserverCameraPreflight::Ready;
}
void* allocateClone(void* context, std::size_t size, std::size_t alignment) {
    if (!context || !alignment || alignment > 4096) return nullptr;
    return static_cast<sead::Heap*>(context)->tryAlloc(size,static_cast<s32>(alignment));
}
void prepareNativeClone(al::CameraDirector* director, std::uint64_t sceneEpoch) {
    const auto* module = hk::ro::getMainModule();
    const bool version100 = module && module->isVersion("100");
    if (nativeClonePreflight(director,version100) != ObserverCameraPreflight::Ready) return;
    const auto* ticket = director->mPoseUpdaters[0]->mTicket;
    const auto key = reinterpret_cast<std::uintptr_t>(ticket);
    if (sClones.find(key)) return;
    auto* slot = sClones.reserve(key);
    if (!slot) {
        if (!sCloneLimitReported) output("OBSERVER_CLONE result=scene_limit\n");
        sCloneLimitReported = true;
        return;
    }
    ObserverPrivateNativeFunctions native;
    const auto text = module->text();
    if (resolveObserverPrivateNative(module->getBuildId(),16,true,
            reinterpret_cast<const std::uint8_t*>(text.start()),text.size(),native) != ObserverPrivateNativeStatus::Ready) {
        output("OBSERVER_CLONE result=native_unavailable\n");
        return;
    }
    auto* heap = al::getSceneHeap();
    if (!heap || heap->getFreeSize() < 2*1024*1024 || heap->getMaxAllocatableSize(8) < 128*1024 ||
        sceneEpoch != sSceneEpoch.load(std::memory_order_acquire)) {
        output("OBSERVER_CLONE result=scene_heap_unavailable\n");
        return;
    }
    sead::ScopedCurrentHeapSetter setter(heap);
    auto clone = createObserverPrivateClone(director,native,allocateClone,heap,nullptr,nullptr,nativeClonePreflight);
    if (sceneEpoch != sSceneEpoch.load(std::memory_order_acquire)) return;
    slot->clone.clone = clone;
    slot->failed = clone.status != ObserverPrivateCloneStatus::Created || !clone.ticket;
    if (!slot->failed && !prepareObserverPrivateView(slot->clone.view,*director->mPoseUpdaters[0],
            reinterpret_cast<const std::uint8_t*>(text.start()),text.size(),allocateClone,heap))
        slot->failed = true;
    char line[160];
    std::snprintf(line,sizeof(line),"OBSERVER_CLONE frame=%lld result=%s status=%d\n",tasFrame(),
                  slot->failed ? "failed" : "created",static_cast<int>(clone.status));
    output(line);
}
void setStatus(Status status) {
    if (sStatus.exchange(status,std::memory_order_acq_rel) == status) return;
    const char* names[] = {"Off", "Following", "Scene", "Camera", "Player", "Freecam", "Collision", "Paused", "Demo", "Waiting"};
    char line[128];
    std::snprintf(line,sizeof(line),"OBSERVER_STATUS frame=%lld status=%s\n",tasFrame(),names[static_cast<unsigned>(status)]);
    output(line);
}
bool arrowFailure(const char* reason) {
    if (!sArrowFailure || std::strcmp(sArrowFailure,reason)) {
        char line[160];
        std::snprintf(line,sizeof(line),"OBSERVER_COLLISION frame=%lld reason=%s\n",tasFrame(),reason);
        output(line);
    }
    sArrowFailure = reason;
    return false;
}
void logPoolLayout(const unsigned char* holder) {
    static int sLogged = 0;
    if (sLogged >= 16) return;
    ++sLogged;
    std::uint32_t count, capacity; std::uintptr_t pointers, head, base;
    std::memcpy(&count,holder,4); std::memcpy(&capacity,holder+4,4);
    std::memcpy(&pointers,holder+8,8); std::memcpy(&head,holder+0x10,8); std::memcpy(&base,holder+0x18,8);
    char line[200];
    std::snprintf(line,sizeof(line),"OBSERVER_POOL frame=%lld count=%u capacity=%u pointers=%lx head=%lx base=%lx\n",
                  tasFrame(),count,capacity,(unsigned long)pointers,(unsigned long)head,(unsigned long)base);
    output(line);
}
void logPoser(const al::CameraDirector* director) {
    const auto* updater = director && director->mPoseUpdaters && director->mCountCameraPoseUpdaters > 0 ? director->mPoseUpdaters[0] : nullptr;
    const auto* ticket = updater ? updater->mTicket : nullptr;
    const auto* poser = ticket ? ticket->mPoser : nullptr;
    const char* name = poser && poser->mPoserName ? poser->mPoserName : "unavailable";
    if (std::strncmp(sLastPoser,name,sizeof(sLastPoser)-1) == 0) return;
    std::snprintf(sLastPoser,sizeof(sLastPoser),"%s",name);
    char line[320];
    std::snprintf(line,sizeof(line),"OBSERVER_POSER frame=%lld name=%s\n",tasFrame(),sLastPoser);
    output(line);
}

bool freecamEnabled() {
    auto* manager = DevGuiManager::instance();
    auto* freecam = manager ? manager->getWindow<WindowFreecam>(windowNameFreecam) : nullptr;
    return freecam && freecam->mEnabled;
}
// The pose last shown by the observer. A newly active native clone starts here
// so a camera ticket change continues from the visible view, as in the game.
ObserverDrawPose sLastPose{};
int sBlendRemaining = 0;
std::uintptr_t sBlendTicket = 0;
bool sLastPoseValid = false;
void passthrough(Status status) {
    sLastPoseValid = false;
    sNativeActiveTicket = 0;
    sBlendRemaining = 0;
    sBlendTicket = UINTPTR_MAX;
    sReady.update(false);
    sInput.clear();
    setStatus(status);
}
// A short collision outage keeps the last observer pose instead of snapping
// to the TAS camera and waiting for the ready gate again.
unsigned sCollisionHold = 0;
void collisionUnavailable() {
    if (sStatus.load(std::memory_order_acquire) == Status::Following && sCollisionHold < 30) { ++sCollisionHold; return; }
    passthrough(Status::Collision);
}
ObserverFollow::Vec value(const sead::Vector3f& v) { return {v.x,v.y,v.z}; }

// A camera switch eases from the shown view to the new camera over half a
// second, like the game's own interpolation, instead of cutting.
constexpr int cBlendFrames = 30;
sead::Vector3f sBlendAtOffset{}, sBlendFromOffset{};
void startBlend(const ObserverDrawPose& from, const ObserverDrawPose& to) {
    sBlendAtOffset = from.target-to.target;
    sBlendFromOffset = from.position-from.target;
    sBlendRemaining = cBlendFrames;
}
void applyBlend(ObserverDrawPose& pose) {
    if (sBlendRemaining <= 0) return;
    const float t = 1.f-float(--sBlendRemaining)/cBlendFrames, k = 1.f-t*t*(3.f-2.f*t);
    const auto to = pose.position-pose.target;
    auto angles = [](const sead::Vector3f& v, float& yaw, float& pitch, float& dist) {
        dist = std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
        yaw = std::atan2(v.x,v.z); pitch = dist > 0.001f ? std::asin(ObserverFollow::clamp(v.y/dist,-1.f,1.f)) : 0.f;
    };
    float y0,p0,d0,y1,p1,d1;
    angles(sBlendFromOffset,y0,p0,d0); angles(to,y1,p1,d1);
    float dy = std::remainder(y0-y1,2.f*ObserverFollow::pi);
    const float yaw = y1+dy*k, pitch = p1+(p0-p1)*k, dist = d1+(d0-d1)*k, h = std::cos(pitch);
    pose.target += sBlendAtOffset*k;
    pose.position = pose.target+sead::Vector3f{std::sin(yaw)*h*dist,std::sin(pitch)*dist,std::cos(yaw)*h*dist};
}
sead::Vector3f vector(ObserverFollow::Vec v) { return {v.x,v.y,v.z}; }

// Snapshot the native Arrow scratch, result pool, filters, and keeper state.
class SharedCollisionScope {
public:
    explicit SharedCollisionScope(al::CollisionDirector* director) : mDirector(director) {
        auto* module = hk::ro::getMainModule();
        constexpr unsigned char id[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
        if (!module || !module->isVersion("100") || !module->getBuildId() || std::memcmp(module->getBuildId(), id, sizeof(id))) { arrowFailure("unsupported build"); return; }
        auto base = module->text().start();
        auto address = base + 0x1dd9498;
        auto data = module->data();
        if (address < data.start() || address > data.end() || data.end()-address < sizeof(sRingBackup)) { arrowFailure("ring outside data"); return; }
        mRing = reinterpret_cast<unsigned char*>(address);
        std::uintptr_t entries = 0;
        std::uint32_t capacity = 0;
        std::memcpy(&entries,mRing,8); std::memcpy(&capacity,mRing+8,4);
        if (entries != address+0x18 || capacity != 512) { arrowFailure("unexpected ring layout"); return; }
        if (!director || !director->mStrikeArrowHitInfos || !director->mCollisionPartsKeeperPtrArray) { arrowFailure("missing collision director or holder"); return; }
        mHolder = reinterpret_cast<unsigned char*>(director->mStrikeArrowHitInfos);
        if (!observerArrowPool(mHolder,mPool)) { logPoolLayout(mHolder); arrowFailure("unexpected result pool layout"); return; }
        if (sCollisionBusy.test_and_set(std::memory_order_acquire)) { arrowFailure("query busy"); return; }
        mActive = true;
        mKeeperSlot = reinterpret_cast<unsigned char*>(director->mCollisionPartsKeeperPtrArray)+8;
        std::memcpy(&mKeeperValue,mKeeperSlot,sizeof(mKeeperValue));
        mActiveKeeper = director->mActivePartsKeeper;
        mPartsFilter = director->mCollisionPartsFilterBase;
        mTriangleFilter = director->mTriangleFilterBase;
        std::memcpy(mSavedHolder,mHolder,sizeof(mSavedHolder));
        std::memcpy(sPoolBackup,reinterpret_cast<void*>(mPool),sizeof(sPoolBackup));
        std::memcpy(sRingBackup,mRing,sizeof(sRingBackup));
    }
    ~SharedCollisionScope() { restore(); }
    explicit operator bool() const { return mActive; }
    bool restore() {
        if (!mActive) return false;
        std::memcpy(reinterpret_cast<void*>(mPool),sPoolBackup,sizeof(sPoolBackup));
        std::memcpy(mHolder,mSavedHolder,sizeof(mSavedHolder));
        std::memcpy(mRing,sRingBackup,sizeof(sRingBackup));
        std::memcpy(mKeeperSlot,&mKeeperValue,sizeof(mKeeperValue));
        mDirector->mActivePartsKeeper = mActiveKeeper;
        mDirector->mCollisionPartsFilterBase = mPartsFilter;
        mDirector->mTriangleFilterBase = mTriangleFilter;
        bool mismatch = std::memcmp(mHolder,mSavedHolder,sizeof(mSavedHolder)) || std::memcmp(reinterpret_cast<void*>(mPool),sPoolBackup,sizeof(sPoolBackup)) ||
            std::memcmp(mRing,sRingBackup,sizeof(sRingBackup)) || std::memcmp(mKeeperSlot,&mKeeperValue,sizeof(mKeeperValue)) ||
            mDirector->mActivePartsKeeper != mActiveKeeper || mDirector->mCollisionPartsFilterBase != mPartsFilter || mDirector->mTriangleFilterBase != mTriangleFilter;
        if (mismatch)
            ++sRestoreMismatches;
        if (!sReported || sRestoreMismatches) {
            Logger::log("Observer collision restore mismatches: %u\n",sRestoreMismatches);
            sReported = true;
    }
    sCollisionBusy.clear(std::memory_order_release);
    mActive = false;
    if (sArrowFailure) {
        char line[128];
        std::snprintf(line,sizeof(line),"OBSERVER_COLLISION frame=%lld reason=ready\n",tasFrame());
        output(line);
        sArrowFailure = nullptr;
    }
    return !mismatch;
    }
private:
    al::CollisionDirector* mDirector = nullptr;
    al::ICollisionPartsKeeper* mActiveKeeper = nullptr;
    al::CollisionPartsFilterBase* mPartsFilter = nullptr;
    al::TriangleFilterBase* mTriangleFilter = nullptr;
    unsigned char *mRing = nullptr, *mHolder = nullptr, *mKeeperSlot = nullptr;
    std::uintptr_t mPool = 0, mKeeperValue = 0;
    unsigned char mSavedHolder[0x20]{};
    bool mActive = false;
};

struct PrimarySnapshot {
    struct Input { float x = 0, y = 0; bool reset = false, zoom = false, zoomIn = false, zoomOut = false, present = false; };
    al::CameraTicket* ticket = nullptr;
    al::CameraInputHolder* holder = nullptr;
    std::uintptr_t defaultInput = 0, inputs[2]{};
    sead::Vector3f pos{}, at{}, up{};
    sead::Matrix34f matrix{};
    Input sampled[2]{};
};
bool primarySnapshot(const al::CameraDirector* director, PrimarySnapshot& out) {
    if (!director || !director->mPoseUpdaters || director->mCountCameraPoseUpdaters < 1 ||
        !director->mPoseUpdaters[0] || !director->mInputHolder || !director->mInputHolder->mInputs ||
        director->mInputHolder->mInputsSize != 2) return false;
    auto* updater = director->mPoseUpdaters[0];
    out.ticket = updater->mTicket; out.holder = director->mInputHolder;
    out.defaultInput = reinterpret_cast<std::uintptr_t>(out.holder->mDefaultInput);
    out.inputs[0] = ObserverPrivateInput::slotBits(*out.holder,0);
    out.inputs[1] = ObserverPrivateInput::slotBits(*out.holder,1);
    for (int i = 0; i < 2; ++i) {
        const auto bits = out.inputs[i] ? out.inputs[i] : out.defaultInput;
        auto* input = reinterpret_cast<const al::ICameraInput*>(bits);
        if (!input) continue;
        sead::Vector2f stick{};
        input->calcInputStick(&stick);
        out.sampled[i] = {stick.x,stick.y,input->isTriggerReset(),input->isHoldZoom(),
                          input->isHoldSnapShotZoomIn(),input->isHoldSnapShotZoomOut(),true};
    }
    out.pos = updater->mLookAtCamera.mPos; out.at = updater->mLookAtCamera.mAt;
    out.up = updater->mLookAtCamera.mUp; out.matrix = updater->mLookAtCamera.getMatrix();
    return true;
}
bool samePrimary(const PrimarySnapshot& a, const PrimarySnapshot& b) {
    for (int i = 0; i < 2; ++i) {
        const auto& x = a.sampled[i]; const auto& y = b.sampled[i];
        if (std::memcmp(&x.x,&y.x,sizeof(float)) || std::memcmp(&x.y,&y.y,sizeof(float)) ||
            x.reset != y.reset || x.zoom != y.zoom || x.zoomIn != y.zoomIn || x.zoomOut != y.zoomOut || x.present != y.present) return false;
    }
    return a.ticket == b.ticket && a.holder == b.holder && a.defaultInput == b.defaultInput &&
        a.inputs[0] == b.inputs[0] && a.inputs[1] == b.inputs[1] &&
        !std::memcmp(&a.pos,&b.pos,sizeof(a.pos)) && !std::memcmp(&a.at,&b.at,sizeof(a.at)) &&
        !std::memcmp(&a.up,&b.up,sizeof(a.up)) && !std::memcmp(&a.matrix,&b.matrix,sizeof(a.matrix));
}
unsigned sNativeMismatchCount = 0;
bool sNativeMismatchReported = false;
bool updateNative(al::CameraDirector* director, PlayerActorHakoniwa* player,
                  const ObserverCameraInput::Sample& input, bool reset, ObserverDrawPose& pose, float& fovy) {
    if (!director || !director->mPoseUpdaters || !director->mPoseUpdaters[0]) return false;
    auto* updater = director->mPoseUpdaters[0];
    auto* slot = sClones.usable(reinterpret_cast<std::uintptr_t>(updater->mTicket));
    if (!slot || !slot->clone.clone.ticket || !slot->clone.clone.input || !slot->clone.view.view) return false;
    auto fail = [&](const char* reason) {
        slot->failed = true;
        char line[160];
        std::snprintf(line,sizeof(line),"OBSERVER_NATIVE frame=%lld result=fallback reason=%s\n",tasFrame(),reason);
        output(line);
        return false;
    };
    if (!updater->mProjection || !updater->mViewInfo) return fail("view unavailable");
    auto* targetHolder = director->mTargetHolder;
    if (!targetHolder || targetHolder->mViewTargetSize < 2 || !targetHolder->mViewTargetArray || !targetHolder->mViewTargetInfo) return fail("target unavailable");
    auto* fallback = targetHolder->mTargetArray.isEmpty() ? nullptr : targetHolder->mTargetArray.front();
    auto* target0 = targetHolder->mViewTargetArray[0] ? targetHolder->mViewTargetArray[0] : fallback;
    auto* target1 = targetHolder->mViewTargetArray[1] ? targetHolder->mViewTargetArray[1] : fallback;
    if (!target0 || target0 != target1 || slot->clone.clone.sceneInfo->collisionDirector != player->getCollisionDirector()) return fail("target or collision mismatch");
    auto* module = hk::ro::getMainModule();
    if (!module || module->text().size() < 0x833534+16) return fail("start unavailable");
    auto* code = reinterpret_cast<const std::uint8_t*>(module->text().start()) + 0x833534;
    constexpr std::uint8_t appearCode[] = {0xff,0x03,0x01,0xd1,0xf5,0x0b,0x00,0xf9,0xf4,0x4f,0x02,0xa9,0xfd,0x7b,0x03,0xa9};
    if (std::memcmp(code,appearCode,sizeof(appearCode))) return fail("start code mismatch");
    PrimarySnapshot before, after;
    if (!primarySnapshot(director,before)) return fail("primary unavailable");
    SharedCollisionScope collision(player->getCollisionDirector());
    if (!collision) return fail("collision unavailable");
    auto* poser = slot->clone.clone.ticket->mPoser;
    if (!poser) return fail("poser unavailable");
    slot->clone.clone.input->setSample(input);
    slot->clone.clone.input->beginStep();
    const auto ticket = reinterpret_cast<std::uintptr_t>(updater->mTicket);
    if (!slot->clone.started || reset || ticket != sNativeActiveTicket) {
        auto* privateView = slot->clone.view.view;
        auto* camera = slot->clone.view.camera;
        if (!reset && sLastPoseValid) {
            camera->mPos = sLastPose.position; camera->mAt = sLastPose.target; camera->mUp = sLastPose.up;
            camera->updateViewMatrix();
        } else {
            camera->mPos = updater->mLookAtCamera.mPos; camera->mAt = updater->mLookAtCamera.mAt; camera->mUp = updater->mLookAtCamera.mUp;
            camera->getMatrix() = updater->mLookAtCamera.getMatrix();
        }
        slot->clone.view.projection->copyFrom(*updater->mProjection);
        privateView->isFirstCalc = updater->mViewInfo->isFirstCalc;
        poser->setViewInfo(privateView);
        al::CameraStartInfo startInfo{};
        using Appear = void (*)(al::CameraPoser*,const al::CameraStartInfo&);
        reinterpret_cast<Appear>(const_cast<std::uint8_t*>(code))(poser,startInfo);
        slot->clone.started = true;
    }
    poser->movement();
    poser->calcCameraPose(slot->clone.view.camera);
    const bool restored = collision.restore();
    const bool stable = primarySnapshot(director,after) && samePrimary(before,after);
    if (!restored || !stable) {
        slot->failed = true;
        ++sNativeMismatchCount;
        Logger::log("Observer native state mismatches: %u\n",sNativeMismatchCount);
        return fail("state mismatch");
    }
    if (!sNativeMismatchReported) {
        Logger::log("Observer native state mismatches: %u\n",sNativeMismatchCount);
        sNativeMismatchReported = true;
    }
    const auto& camera = *slot->clone.view.camera;
    const float nativeFovy = poser->mFovyDegree;
    if (!std::isfinite(nativeFovy) || nativeFovy <= 1.f || nativeFovy >= 179.f ||
        !std::isfinite(camera.mPos.x) || !std::isfinite(camera.mPos.y) || !std::isfinite(camera.mPos.z) ||
        !std::isfinite(camera.mAt.x) || !std::isfinite(camera.mAt.y) || !std::isfinite(camera.mAt.z) ||
        !std::isfinite(camera.mUp.x) || !std::isfinite(camera.mUp.y) || !std::isfinite(camera.mUp.z)) return fail("invalid pose");
    const auto forward = camera.mAt-camera.mPos;
    const double fx = forward.x, fy = forward.y, fz = forward.z;
    const double ux = camera.mUp.x, uy = camera.mUp.y, uz = camera.mUp.z;
    const double forwardSq = fx*fx+fy*fy+fz*fz, upSq = ux*ux+uy*uy+uz*uz;
    const double cx = fy*uz-fz*uy, cy = fz*ux-fx*uz, cz = fx*uy-fy*ux;
    if (forwardSq < 1e-12 || upSq < 1e-12 || cx*cx+cy*cy+cz*cz <= forwardSq*upSq*1e-12) return fail("degenerate pose");
    pose = {camera.mPos,camera.mAt,camera.mUp};
    fovy = nativeFovy;
    return true;
}

bool arrow(PlayerActorHakoniwa* player, const sead::Vector3f& at, const sead::Vector3f& delta, bool& hit, float& distance) {
    SharedCollisionScope scope(player->getCollisionDirector());
    if (!scope) return false;
    sead::Vector3f hitPos;
    hit = alCollisionUtil::getFirstPolyOnArrow(player,&hitPos,nullptr,at,delta,nullptr,nullptr);
    if (hit) distance = ObserverFollow::length(value(hitPos-at));
    return scope.restore();
}
}
bool enabled() { return sEnabled.load(std::memory_order_acquire); }
void setEnabled(bool value) { sEnabled.store(value,std::memory_order_release); sEpoch.fetch_add(1,std::memory_order_acq_rel); }
float sensitivity() { return sSensitivity.load(std::memory_order_relaxed); }
void setSensitivity(float value) { sSensitivity.store(ObserverFollow::clamp(value,.25f,2.f),std::memory_order_relaxed); }
const char* statusText() {
    if (!enabled()) return "Off";
    switch (sStatus.load(std::memory_order_acquire)) {
    case Status::Following: return "Following";
    case Status::Freecam: return "Passthrough: Freecam";
    case Status::Player: return "Passthrough: player unavailable";
    case Status::Camera: return "Passthrough: unsupported camera";
    case Status::Collision: return "Passthrough: collision unavailable";
    case Status::Paused: return "Passthrough: paused";
    case Status::Demo: return "Passthrough: demo";
    case Status::Waiting: return "Passthrough: waiting";
    default: return "Passthrough: scene unavailable";
    }
}
void resetScene() { sSceneEpoch.fetch_add(1,std::memory_order_acq_rel); sEpoch.fetch_add(1,std::memory_order_acq_rel); }
void update(al::Scene* scene) {
    if (sUpdateBusy.test_and_set(std::memory_order_acquire)) return;
    struct UpdateGuard { ~UpdateGuard() { sUpdateBusy.clear(std::memory_order_release); } } guard;
    auto epoch = sEpoch.load(std::memory_order_acquire);
    auto sceneEpoch = sSceneEpoch.load(std::memory_order_acquire);
    if (sCloneSceneEpoch != sceneEpoch) { sCloneSceneEpoch = sceneEpoch; sClones.clear(); sCloneLimitReported = false; sNativeActiveTicket = 0; }
    if (sStateEpoch != epoch) {
        sStateEpoch = epoch; ObserverFollow::reset(sFollow); sInput.clear(); sReady.update(false); sLastPoser[0] = 0;
        sClones.forEach([](auto& entry) { entry.clone.started = false; });
        sNativeActiveTicket = 0;
    }
    if (!scene || scene != tryGetScene() || !scene->mIsAlive || !isInStageScene(scene)) { passthrough(Status::Scene); return; }
    auto* kit = scene->getLiveActorKit();
    auto* director = kit ? kit->getCameraDirector() : nullptr;
    logPoser(director);
    if (!enabled()) { passthrough(Status::Off); return; }
    if (freecamEnabled()) { passthrough(Status::Freecam); return; }
    if (al::isNerve(scene,&StageSceneNrvStagePause::sInstance)) { passthrough(Status::Paused); return; }
    auto* player = tryGetPlayerActorHakoniwa(scene);
    if (!player || rs::isPlayer2D(player)) { passthrough(Status::Player); return; }
    // During a demo the observer keeps its own view without input; only a demo
    // with no observer view yet (such as a stage start) shows the TAS camera.
    const bool demo = rs::isActiveDemo(player);
    if (demo && !sLastPoseValid) { passthrough(Status::Demo); return; }
    if (!director || !director->mPoseUpdaters || director->mCountCameraPoseUpdaters < 1) { passthrough(Status::Camera); return; }
    prepareNativeClone(director,sceneEpoch);
    auto* updater = director->mPoseUpdaters[0];
    if (!updater || !updater->mProjection) { passthrough(Status::Camera); return; }
    if (demo) sInput.clear();
    else sampleObserverPhysicalInput(sInput);
    sInput.beginStep();
    // Keep the fallback follow on the native view so a switch to it is seamless.
    if (sNativeActiveTicket && sLastPoseValid && !sInput.isTriggerReset())
        ObserverFollow::initialize(sFollow,value(sLastPose.position),value(sLastPose.target));
    if (!sFollow.initialized || sInput.isTriggerReset())
        if (!ObserverFollow::initialize(sFollow,value(updater->mLookAtCamera.mPos),value(updater->mLookAtCamera.mAt))) { passthrough(Status::Camera); return; }
    sead::Vector2f stick; sInput.calcInputStick(&stick);
    ObserverFollow::Input input{stick.x,stick.y,sInput.isHoldSnapShotZoomIn(),sInput.isHoldSnapShotZoomOut(),false};
    auto playerPos = value(al::getTrans(player));
    auto target = ObserverFollow::desired(sFollow,playerPos,input,sensitivity());
    sead::Vector3f ceilingOrigin{playerPos.x,playerPos.y+30.f,playerPos.z};
    bool ceilingHit = false; float ceilingDistance = 0;
    if (!arrow(player,ceilingOrigin,{0.f,70.f,0.f},ceilingHit,ceilingDistance)) { collisionUnavailable(); return; }
    if (ceilingHit) {
        float y = ObserverFollow::targetHeight(playerPos.y,true,ceilingDistance);
        target.eye.y += y-target.at.y;
        target.at.y = y;
    }
    auto at = vector(target.at), delta = vector(target.eye)-at;
    bool hit = false; float distance = 0;
    if (!arrow(player,at,delta,hit,distance)) { collisionUnavailable(); return; }
    auto pose = ObserverFollow::resolve(sFollow,target,hit,distance);
    if (epoch != sEpoch.load(std::memory_order_acquire)) { passthrough(Status::Scene); return; }
    sCollisionHold = 0;
    if (!sReady.update(true)) { setStatus(Status::Waiting); return; }
    ObserverDrawPose outputPose{vector(pose.eye),vector(pose.at),{0,1,0}};
    ObserverCameraInput::Sample nativeInput;
    nativeInput.rightStick = {ObserverFollow::clamp(stick.x*sensitivity(),-1.f,1.f),ObserverFollow::clamp(stick.y*sensitivity(),-1.f,1.f)};
    nativeInput.zoomIn = input.zoomIn; nativeInput.zoomOut = input.zoomOut;
    nativeInput.resetRight = sInput.isTriggerReset();
    float fovy = -1.f;
    const bool native = updateNative(director,player,nativeInput,sInput.isTriggerReset(),outputPose,fovy);
    const auto activeTicket = native ? reinterpret_cast<std::uintptr_t>(updater->mTicket) : 0;
    if (activeTicket != sNativeActiveTicket) {
        sNativeActiveTicket = activeTicket;
        char line[120];
        std::snprintf(line,sizeof(line),"OBSERVER_NATIVE frame=%lld result=%s\n",tasFrame(),native ? "using" : "fallback");
        output(line);
    }
    if (activeTicket != sBlendTicket) {
        // After the TAS camera was shown, ease from it rather than cutting.
        const ObserverDrawPose shown = sLastPoseValid ? sLastPose
            : ObserverDrawPose{updater->mLookAtCamera.mPos,updater->mLookAtCamera.mAt,updater->mLookAtCamera.mUp};
        sBlendTicket = activeTicket;
        if (!sInput.isTriggerReset()) startBlend(shown,outputPose);
        else sBlendRemaining = 0;
    }
    applyBlend(outputPose);
    if (epoch != sEpoch.load(std::memory_order_acquire)) { passthrough(Status::Scene); return; }
    ObserverDrawMailbox::Snapshot snap{epoch,++sSequence,outputPose,fovy};
    if (sMailbox.tryPublish(snap)) { sLastPose = outputPose; sLastPoseValid = true; setStatus(Status::Following); }
    // Per-frame observer view for diagnosing visible jumps.
    const auto d = outputPose.position-outputPose.target;
    char line[200];
    std::snprintf(line,sizeof(line),"OBSERVER_VIEW frame=%lld native=%d ticket=%lx stick=%.2f,%.2f yaw=%.1f pitch=%.1f dist=%.0f\n",
                  tasFrame(),native ? 1 : 0,(unsigned long)(reinterpret_cast<std::uintptr_t>(updater->mTicket)&0xffffff),stick.x,stick.y,
                  std::atan2(d.x,d.z)*180.f/ObserverFollow::pi,std::atan2(d.y,std::sqrt(d.x*d.x+d.z*d.z))*180.f/ObserverFollow::pi,
                  std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z));
    output(line);
}
bool prepareDraw(Draw& out) {
    if (!enabled() || sStatus.load(std::memory_order_acquire) != Status::Following || freecamEnabled()) return false;
    auto epoch = sEpoch.load(std::memory_order_acquire);
    ObserverDrawMailbox::Snapshot snap;
    if (!sMailbox.tryRead(epoch,snap)) return false;
    auto* scene = tryGetScene();
    if (!scene || !scene->mIsAlive || !isInStageScene(scene) || al::isNerve(scene,&StageSceneNrvStagePause::sInstance)) return false;
    auto* kit = scene->getLiveActorKit(); auto* director = kit ? kit->getCameraDirector() : nullptr;
    if (!director || !director->mPoseUpdaters || director->mCountCameraPoseUpdaters < 1 || !director->mPoseUpdaters[0] || !director->mPoseUpdaters[0]->mProjection || !director->mSceneCameraInfo) return false;
    if (epoch != sEpoch.load(std::memory_order_acquire)) return false;
    out = {director->mSceneCameraInfo,director->mPoseUpdaters[0],snap.pose,snap.fovyDegree};
    return true;
}
}
