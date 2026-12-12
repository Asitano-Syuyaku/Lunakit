#include "compat/Layout.h"
#include "camera/ObserverCamera.h"
#include "camera/ObserverClippedDraw.h"
#include "al/Library/LiveActor/LiveActorFlag.h"
#include "al/Library/LiveActor/ActorSceneInfo.h"
#include "al/Library/Clipping/ClippingActorInfo.h"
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
#include "al/Library/Camera/CameraPoserFlag.h"
#include "al/Project/Camera/CameraInterpole.h"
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
#include "game/System/GameDataFunction.h"
#include "helpers/GetHelper.h"
#include "hk/hook/Trampoline.h"
#include "hk/ro/RoUtil.h"
#include "hk/svc/api.h"
#include "logger/Logger.hpp"
#include "smo-tas/STAS.h"
#include <atomic>
#include <cstring>
#include <cstdio>

namespace ObserverCamera {
namespace {
using ObserverCode::NativeCode;
const ObserverCode::Table* sCode = &ObserverCode::v100;
const compat::Layout* sLayout = &compat::layout100;
bool sSupported = false;
ObserverPrivateNativeFunctions sNative130;

enum class Status { Off, Following, Scene, Camera, Player, Freecam, Collision, Paused, Demo, Waiting, TasIdle };
std::atomic<bool> sEnabled{false};
std::atomic<bool> sTasOnly{true};
std::atomic<bool> sStatusOnScreen{true};
std::atomic<bool> sFrameLogEnabled{false};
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
// Long stages switch between many camera areas; each clone stays in the scene heap.
ObserverCloneRegistry<NativeCloneState,32> sClones;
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
ObserverCameraPreflight nativeClonePreflight(const al::CameraDirector* director, bool supportedBuild) {
    if (!supportedBuild) return ObserverCameraPreflight::UnsupportedBuild;
    if (!director) return ObserverCameraPreflight::DirectorUnavailable;
    if (!director->mPoseUpdaters || director->mCountCameraPoseUpdaters < 1 || !director->mPoseUpdaters[0])
        return ObserverCameraPreflight::ViewUnavailable;
    const auto* ticket = director->mPoseUpdaters[0]->mTicket;
    const auto* poser = ticket ? ticket->mPoser : nullptr;
    if (!ticket || !ticket->mTicketId || !poser || !ObserverPoser::field(poser->mPoserFlag)) return ObserverCameraPreflight::CameraUnavailable;
    if (!isObserverNativeCameraSupported(ObserverPoser::field(poser->mPoserName))) return ObserverCameraPreflight::UnsupportedCamera;
    if (ticket->mPriority < 0 || ticket->mPriority >= 13) return ObserverCameraPreflight::InvalidPriority;
    if (!director->mPoserFactory || !director->mPoserSceneInfo || !director->mInputHolder || !director->mCameraResourceHolder ||
        ObserverPoser::field(poser->mSceneInfo) != director->mPoserSceneInfo || director->mPoserSceneInfo->inputHolder != director->mInputHolder ||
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
    const bool supportedBuild = module && sSupported;
    if (nativeClonePreflight(director,supportedBuild) != ObserverCameraPreflight::Ready) return;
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
    if (sCode == &ObserverCode::v130) native = sNative130;
    else if (resolveObserverPrivateNative(module->getBuildId(),16,true,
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
    const auto freeBefore = heap->getFreeSize();
    sead::ScopedCurrentHeapSetter setter(heap);
    auto clone = createObserverPrivateClone(director,native,allocateClone,heap,nullptr,nullptr,nativeClonePreflight,
                                            sLayout->CameraDirector_size);
    if (sceneEpoch != sSceneEpoch.load(std::memory_order_acquire)) return;
    slot->clone.clone = clone;
    slot->failed = clone.status != ObserverPrivateCloneStatus::Created || !clone.ticket;
    if (!slot->failed && !prepareObserverPrivateView(slot->clone.view,*director->mPoseUpdaters[0],
            reinterpret_cast<const std::uint8_t*>(text.start()),text.size(),allocateClone,heap,*sCode))
        slot->failed = true;
    if (!slot->failed) return;
    char line[160];
    std::snprintf(line,sizeof(line),"OBSERVER_CLONE frame=%lld result=failed status=%d used=%zu free=%zu\n",tasFrame(),
                  static_cast<int>(clone.status),(size_t)(freeBefore-heap->getFreeSize()),(size_t)heap->getFreeSize());
    output(line);
}
template <typename F> F nativeFunction(const NativeCode& code) {
    const auto* module = hk::ro::getMainModule();
    if (!module || !sSupported || module->text().size() < code.offset+16) return nullptr;
    auto* text = reinterpret_cast<std::uint8_t*>(module->text().start())+code.offset;
    return std::memcmp(text,code.bytes,16) ? nullptr : reinterpret_cast<F>(text);
}
using InterpoleStart = void (*)(al::CameraInterpole*,const al::CameraTicket*,f32,s32);
using InterpoleUpdate = void (*)(al::CameraInterpole*,const sead::LookAtCamera&);
using InterpoleIsActive = bool (*)(const al::CameraInterpole*);
using InterpoleMake = void (*)(const al::CameraInterpole*,sead::LookAtCamera*);
struct InterpoleFunctions { InterpoleStart start; InterpoleUpdate update; InterpoleIsActive isActive; InterpoleMake make; };
bool interpoleFunctions(InterpoleFunctions& out) {
    out = {nativeFunction<InterpoleStart>(sCode->cInterpoleStart),nativeFunction<InterpoleUpdate>(sCode->cInterpoleUpdate),
           nativeFunction<InterpoleIsActive>(sCode->cInterpoleIsActive),nativeFunction<InterpoleMake>(sCode->cInterpoleMake)};
    return out.start && out.update && out.isActive && out.make;
}

// The game's own camera interpolation, as CameraPoseUpdater uses it, owned by
// the observer per scene and driven only with private clones. Its work camera
// stands in for the pose updater's view camera.
al::CameraInterpole* sInterpole = nullptr;
sead::LookAtCamera* sInterpoleCamera = nullptr;
std::uint64_t sInterpoleSceneEpoch = 0;
void prepareInterpole(const al::CameraPoseUpdater& primary, std::uint64_t sceneEpoch) {
    if (sInterpoleSceneEpoch == sceneEpoch) return;
    sInterpoleSceneEpoch = sceneEpoch; sInterpole = nullptr; sInterpoleCamera = nullptr;
    using Ctor = void (*)(al::CameraInterpole*);
    using LookCtor = void (*)(sead::LookAtCamera*,const sead::Vector3f&,const sead::Vector3f&,const sead::Vector3f&);
    auto ctor = nativeFunction<Ctor>(sCode->cInterpoleCtor);
    auto lookCtor = nativeFunction<LookCtor>(sCode->cLookAtCtor);
    InterpoleFunctions functions;
    auto* heap = al::getSceneHeap();
    if (!ctor || !lookCtor || !interpoleFunctions(functions) || !heap || heap->getFreeSize() < 1024*1024) {
        output("OBSERVER_INTERPOLE result=unavailable\n");
        return;
    }
    sead::ScopedCurrentHeapSetter setter(heap);
    auto* interpole = static_cast<al::CameraInterpole*>(heap->tryAlloc(sizeof(al::CameraInterpole),8));
    auto* camera = static_cast<sead::LookAtCamera*>(heap->tryAlloc(sizeof(sead::LookAtCamera),8));
    if (!interpole || !camera) { output("OBSERVER_INTERPOLE result=allocation_failed\n"); return; }
    ctor(interpole);
    lookCtor(camera,primary.mLookAtCamera.mPos,primary.mLookAtCamera.mAt,primary.mLookAtCamera.mUp);
    sInterpole = interpole; sInterpoleCamera = camera;
}

// CameraPoseUpdater::trySwitchCamera's start info, built from the previous
// clone. CameraStartParamCtrl::tryApplyParam also writes to its area state,
// so only its reads are mirrored here.
void makeStartInfo(const al::CameraPoseUpdater& updater, const al::CameraTicket& pre, al::CameraStartInfo& info) {
    using FlagQuery = bool (*)(const void*);
    using SwitcherBool = bool (*)(const al::CameraSwitcher*);
    using SwitcherPose = const float* (*)(const al::CameraSwitcher*);
    using Normalize = void (*)(sead::Vector3f*);
    using Atan2 = f32 (*)(f32,f32);
    using Asin = f32 (*)(f32);
    auto* poser = pre.mPoser;
    info.prePriorityType = static_cast<al::CameraTicket::Priority>(pre.mPriority);
    info.preCameraName = poser->getName();
    const auto* flag = reinterpret_cast<const std::uint8_t*>(ObserverPoser::field(poser->mPoserFlag));
    if (flag) {
        info.isInvalidCollidePreCamera = flag[2];
        info.isInvalidKeepPreCameraDistance = flag[7];
        info.isInvalidKeepPreCameraDistanceIfNoCollide = flag[8];
        info.isValidResetPreCameraPose = flag[3];
    }
    const auto* switcher = updater.mSwitcher;
    auto keepPose = nativeFunction<SwitcherBool>(sCode->cIsNextKeepPose);
    auto keepPreSelf = nativeFunction<FlagQuery>(sCode->cKeepPreSelfPose);
    if (!(switcher && keepPose && keepPose(switcher)) && flag && keepPreSelf)
        info.isValidKeepPreSelfCameraPose = keepPreSelf(flag);
    auto absorbing = nativeFunction<FlagQuery>(sCode->cIsAbsorbing);
    info._25 = ObserverPoser::field(poser->mVerticalAbsorber) && absorbing && absorbing(ObserverPoser::field(poser->mVerticalAbsorber));
    if (ObserverPoser::field(poser->mAngleSwingInfo))
        std::memcpy(&info.preCameraSwingAngleH,reinterpret_cast<const std::uint8_t*>(ObserverPoser::field(poser->mAngleSwingInfo))+4,16);
    auto setPose = nativeFunction<SwitcherBool>(sCode->cIsSetNextPoseInfo);
    auto getPose = nativeFunction<SwitcherPose>(sCode->cGetNextPoseInfo);
    auto normalize = nativeFunction<Normalize>(sCode->cNormalize);
    auto atan2 = nativeFunction<Atan2>(sCode->cAtan2);
    auto asin = nativeFunction<Asin>(sCode->cAsin);
    if (switcher && setPose && getPose && normalize && atan2 && asin && setPose(switcher)) {
        const float* pose = getPose(switcher);
        sead::Vector3f dir{pose[0]-pose[3],pose[1]-pose[4],pose[2]-pose[5]};
        normalize(&dir);
        info.isExistNextPoseByPreCamera = true;
        info.nextAngleHByPreCamera = atan2(dir.x,dir.z)*57.2957764f;
        info.nextAngleVByPreCamera = asin(dir.y)*57.2957764f;
    }
    if (const auto* ctrl = reinterpret_cast<const std::uint8_t*>(updater.mStartParamCtrl)) {
        const std::uint8_t* area; std::memcpy(&area,ctrl+32,8);
        if (area) {
            const float *h, *v; std::memcpy(&h,area+112,8); std::memcpy(&v,area+120,8);
            if (h) { info.isExistAreaAngleH = true; info.areaAngleH = *h; }
            if (v) { info.isExistAreaAngleV = true; info.areaAngleV = *v; }
        }
    }
}
ClipRecords<al::LiveActor, 4096> sClipped;

// setClippingInfo (8d72c8/65a5e0) follows scene->director+0x18.
// Holder::setTypeToSphere (8417e0/5b9530) searches four lists linearly.
// Index their stable info objects once per scene, including group and inactive
// actors. Moving between lists does not change the object or its live center.
struct SphereIndex {
    using Info = al::ClippingActorInfo;
    static constexpr unsigned capacity = 32768;
    const Info* entries[capacity]{};
    const void* holder = nullptr;
    int registered = 0;
    unsigned used = 0;

    template<class T>
    static T read(const void* base, unsigned offset) {
        T result;
        std::memcpy(&result, static_cast<const unsigned char*>(base)+offset, sizeof(T));
        return result;
    }

    const Info*& slot(const al::LiveActor* actor) {
        unsigned i = clipHash(actor) % capacity;
        while (entries[i] && entries[i]->mLiveActor != actor) i = (i+1) % capacity;
        return entries[i];
    }

    const Info* find(const al::LiveActor* actor) {
        auto* scene = actor->mSceneInfo;
        if (!scene || !scene->clippingDirector) return nullptr;
        auto* current = read<const void*>(scene->clippingDirector, 0x18);
        if (!current) return nullptr;
        if (holder != current) {
            std::memset(entries, 0, sizeof(entries));
            holder = current;
            registered = used = 0;
        }
        auto& entry = slot(actor);
        if (entry) return entry;
        const int total = read<int>(holder, 4);
        if (registered == total) return nullptr;
        registered = total;
        for (unsigned offset = 8; offset <= 32; offset += 8) {
            auto* list = read<const void*>(holder, offset);
            if (!list) continue;
            const int size = read<int>(list, 4);
            auto** data = read<const Info**>(list, 8);
            for (int i = 0; i < size && used < capacity*3/4; ++i) {
                const auto* info = data[i];
                if (!info || !info->mLiveActor) continue;
                auto& dest = slot(info->mLiveActor);
                if (!dest) ++used;
                dest = info;
            }
        }
        return slot(actor);
    }
} sSpheres;

ClipFrustum sFrustum;
bool sFrustumValid = false;

bool observerVisible(al::LiveActor* actor) {
    const auto* info = sSpheres.find(actor);
    // Synchronized subactors can lack their own registration. Use the
    // ClippingActorInfo constructor defaults in that case.
    const auto* center = info ? info->mTransPtr : nullptr;
    if (!center && actor->mPoseKeeper) center = &al::getTrans(actor);
    if (!center) return true;
    return sFrustum.intersects(center->x, center->y, center->z,
                               info ? info->mClippingRadius : 300.f);
}

void clearClipped() {
    sClipped.clear();
    sSpheres.holder = nullptr;
    sFrustumValid = false;
}

void setStatus(Status status) {
    const auto previous = sStatus.exchange(status,std::memory_order_acq_rel);
    if (previous == status) return;
    // Restore on the movement thread, never in the GUI toggle or a scene destructor.
    // Short passthroughs (pause, waiting, demo without a pose, camera/player gaps) keep the
    // retained models so they do not vanish again when following resumes; nothing is
    // clipped during them that would be retained, because onClipDraw requires Following.
    // A model that is removed twice is harmless: ModelDrawerBase::removeModel only acts on
    // models in its active range.
    if (status == Status::Scene) clearClipped();
    else if (status == Status::Off || status == Status::TasIdle || status == Status::Freecam ||
             status == Status::Collision) sClipped.restore(originalRemoveDraw);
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
    (void)count; (void)capacity; (void)pointers; (void)head; (void)base;
}
void logPoser(const al::CameraDirector* director, const char* stage) {
    const auto* updater = director && director->mPoseUpdaters && director->mCountCameraPoseUpdaters > 0 ? director->mPoseUpdaters[0] : nullptr;
    const auto* ticket = updater ? updater->mTicket : nullptr;
    const auto* poser = ticket ? ticket->mPoser : nullptr;
    const char* name = poser && ObserverPoser::field(poser->mPoserName) ? ObserverPoser::field(poser->mPoserName) : "unavailable";
    if (std::strncmp(sLastPoser,name,sizeof(sLastPoser)-1) == 0) return;
    std::snprintf(sLastPoser,sizeof(sLastPoser),"%s",name);
    (void)stage;
}

bool freecamEnabled() {
    auto* manager = DevGuiManager::instance();
    auto* freecam = manager ? manager->getWindow<WindowFreecam>(windowNameFreecam) : nullptr;
    return freecam && freecam->mEnabled;
}
// The pose last shown by the observer. A camera switch interpolates from it.
struct CullingView { sead::Matrix34f view; sead::Matrix44f projection; };
CullingView sCullingViews[2];
std::atomic<int> sCullingView{-1};
// Per-buffer sequence (odd while written) so a reader never uses a torn copy.
std::atomic<unsigned> sCullingSeq[2]{};
ObserverDrawPose sLastPose{};
float sLastFovy = -1.f;
bool sLastPoseValid = false;
void passthrough(Status status) {
    sLastPoseValid = false;
    sNativeActiveTicket = 0;
    sCullingView.store(-1,std::memory_order_release);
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

sead::Vector3f vector(ObserverFollow::Vec v) { return {v.x,v.y,v.z}; }

// Snapshot the native Arrow scratch, result pool, filters, and keeper state.
class SharedCollisionScope {
public:
    explicit SharedCollisionScope(al::CollisionDirector* director) : mDirector(director) {
        auto* module = hk::ro::getMainModule();
        if (!module || !sSupported || !module->getBuildId() || std::memcmp(module->getBuildId(), sCode->id, 16)) { arrowFailure("unsupported build"); return; }
        auto base = module->text().start();
        auto address = base + sLayout->ArrowRing_mainOffset;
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
        if (mismatch) {
            Logger::log("Observer collision restore mismatches: %u\n",sRestoreMismatches);
            sReported = true;
    }
    sCollisionBusy.clear(std::memory_order_release);
    mActive = false;
    sArrowFailure = nullptr;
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
const char* sLastNativeTransientReason = nullptr;
bool updateNative(al::CameraDirector* director, PlayerActorHakoniwa* player, const ObserverCameraInput::Sample& input,
                  bool reset, bool demo, const ObserverDrawPose& shown, float shownFovy, ObserverDrawPose& pose, float& fovy,
                  std::uintptr_t& usedTicket) {
    if (!director || !director->mPoseUpdaters || !director->mPoseUpdaters[0]) return false;
    auto* updater = director->mPoseUpdaters[0];
    // A demo camera is not cloned; the camera active before it keeps following
    // Mario by its own rules, still taking the observer's input, until the demo ends.
    auto ticket = reinterpret_cast<std::uintptr_t>(updater->mTicket);
    if (demo && sNativeActiveTicket && sClones.usable(sNativeActiveTicket)) ticket = sNativeActiveTicket;
    usedTicket = ticket;
    auto* slot = sClones.usable(ticket);
    if (!slot || !slot->clone.clone.ticket || !slot->clone.clone.input || !slot->clone.view.view) return false;
    auto fail = [&](const char* reason) {
        slot->failed = true;
        char line[160];
        std::snprintf(line,sizeof(line),"OBSERVER_NATIVE frame=%lld result=fallback reason=%s\n",tasFrame(),reason);
        output(line);
        return false;
    };
    auto transient = [&](const char* reason) {
        if (!sLastNativeTransientReason || std::strcmp(sLastNativeTransientReason,reason)) {
            char line[160];
            std::snprintf(line,sizeof(line),"OBSERVER_NATIVE frame=%lld result=fallback reason=%s\n",tasFrame(),reason);
            output(line);
            sLastNativeTransientReason = reason;
        }
        return false;
    };
    if (!updater->mProjection || !updater->mViewInfo) return transient("view unavailable");
    auto* targetHolder = director->mTargetHolder;
    if (!targetHolder || targetHolder->mViewTargetSize < 2 || !targetHolder->mViewTargetArray || !targetHolder->mViewTargetInfo) return transient("target unavailable");
    auto* fallback = targetHolder->mTargetArray.isEmpty() ? nullptr : targetHolder->mTargetArray.front();
    auto* target0 = targetHolder->mViewTargetArray[0] ? targetHolder->mViewTargetArray[0] : fallback;
    if (slot->clone.clone.sceneInfo->collisionDirector != player->getCollisionDirector()) return fail("collision mismatch");
    // The private view has index 1, so its poser reads view 1's target. The
    // TAS camera's target (view 0) changes on captures and the like; view 1 is
    // pointed at it only for this update and restored before the comparison.
    if (!target0) return false;
    auto*& viewTarget1 = targetHolder->mViewTargetArray[1];
    al::CameraTargetBase* const savedTarget1 = viewTarget1;
    auto* module = hk::ro::getMainModule();
    if (!module || module->text().size() < sCode->appearCode.offset+16) return fail("start unavailable");
    auto* code = reinterpret_cast<const std::uint8_t*>(module->text().start()) + sCode->appearCode.offset;
    if (std::memcmp(code,sCode->appearCode.bytes,16)) return fail("start code mismatch");
    InterpoleFunctions interpole;
    if (!sInterpole || !sInterpoleCamera || !interpoleFunctions(interpole)) return fail("interpole unavailable");
    PrimarySnapshot before, after;
    if (!primarySnapshot(director,before)) return transient("primary unavailable");
    SharedCollisionScope collision(player->getCollisionDirector());
    if (!collision) return transient("collision unavailable");
    auto* poser = slot->clone.clone.ticket->mPoser;
    if (!poser) return fail("poser unavailable");
    slot->clone.clone.input->setSample(input);
    slot->clone.clone.input->beginStep();
    const bool switched = !slot->clone.started || reset || ticket != sNativeActiveTicket;
    auto* previous = switched && !reset ? sClones.usable(sNativeActiveTicket) : nullptr;
    if (previous && (!previous->clone.started || !previous->clone.clone.ticket || !previous->clone.clone.ticket->mPoser)) previous = nullptr;
    auto* work = sInterpoleCamera;
    viewTarget1 = target0;
    auto setWork = [&](const sead::Vector3f& pos, const sead::Vector3f& at, const sead::Vector3f& up) {
        work->mPos = pos; work->mAt = at; work->mUp = up; work->updateViewMatrix();
    };
    if (switched) {
        auto* privateView = slot->clone.view.view;
        auto* camera = slot->clone.view.camera;
        if (!reset) {
            camera->mPos = shown.position; camera->mAt = shown.target; camera->mUp = shown.up;
            camera->updateViewMatrix();
        } else {
            camera->mPos = updater->mLookAtCamera.mPos; camera->mAt = updater->mLookAtCamera.mAt; camera->mUp = updater->mLookAtCamera.mUp;
            camera->getMatrix() = updater->mLookAtCamera.getMatrix();
        }
        slot->clone.view.projection->copyFrom(*updater->mProjection);
        privateView->isFirstCalc = updater->mViewInfo->isFirstCalc;
        ObserverPoser::field(poser->mViewInfo) = privateView;
        al::CameraStartInfo startInfo{};
        if (previous) makeStartInfo(*updater,*previous->clone.clone.ticket,startInfo);
        using Appear = void (*)(al::CameraPoser*,const al::CameraStartInfo&);
        reinterpret_cast<Appear>(const_cast<std::uint8_t*>(code))(poser,startInfo);
        slot->clone.started = true;
        if (reset) {
            if (interpole.isActive(sInterpole)) sInterpole->requestCancel();
            sInterpole->setTicket(slot->clone.clone.ticket);
        } else if (previous) {
            // As trySwitchCamera: interpolate from the shown view with the switcher's step.
            using Transfer = bool (*)(const al::CameraParamTransfer*,al::CameraPoser*,al::CameraPoser*);
            using SwitcherInt = s32 (*)(const al::CameraSwitcher*);
            auto nextStep = nativeFunction<SwitcherInt>(sCode->cNextInterpoleStep);
            sInterpole->setTicket(previous->clone.clone.ticket);
            interpole.start(sInterpole,slot->clone.clone.ticket,shownFovy,
                            updater->mSwitcher && nextStep ? nextStep(updater->mSwitcher) : -1);
            auto transfer = nativeFunction<Transfer>(sCode->cTransferParam);
            if (updater->mParamTransfer && transfer) transfer(updater->mParamTransfer,previous->clone.clone.ticket->mPoser,poser);
        } else {
            // From the TAS camera or the fallback follow, which are not posers:
            // the interpolation starts at that view with the new camera's own step.
            if (interpole.isActive(sInterpole)) sInterpole->requestCancel();
            setWork(shown.position,shown.target,shown.up);
            interpole.update(sInterpole,*work);
            sInterpole->setTicket(slot->clone.clone.ticket);
            interpole.start(sInterpole,slot->clone.clone.ticket,shownFovy,-1);
        }
    }
    poser->movement();
    poser->calcCameraPose(work);
    interpole.update(sInterpole,*work);
    interpole.make(sInterpole,work);
    viewTarget1 = savedTarget1;
    const bool interpolating = interpole.isActive(sInterpole);
    // As exeActive: CameraPoser::getFovyDegree also covers snapshot control.
    using GetFovy = f32 (*)(const al::CameraPoser*);
    auto getFovy = nativeFunction<GetFovy>(sCode->cPoserFovy);
    const float nativeFovy = interpolating ? sInterpole->getFovyDegree() : (getFovy ? getFovy(poser) : ObserverPoser::field(poser->mFovyDegree));
    const bool restored = collision.restore();
    const bool stable = primarySnapshot(director,after) && samePrimary(before,after);
    if (!restored || !stable) {
        slot->failed = true;
        ++sNativeMismatchCount;
        Logger::log("Observer native state mismatches: %u\n",sNativeMismatchCount);
        return fail("state mismatch");
    }

    // The clones share one view in the game, so each private view shows the result.
    work->mUp.normalize();
    sClones.forEach([&](auto& entry) {
        if (!entry.clone.view.camera || !entry.clone.view.view) return;
        auto* view = entry.clone.view.camera;
        view->mPos = work->mPos; view->mAt = work->mAt; view->mUp = work->mUp;
        view->updateViewMatrix();
        entry.clone.view.view->isActiveInterpole = interpolating;
    });
    const auto& camera = *work;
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
    sLastNativeTransientReason = nullptr;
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
// Model submesh culling (al::ModelCtrl::updateSubMesh, render-only) uses the
// view 0 camera, so terrain outside the TAS camera's view would be missing
// from the observer view. While the observer is shown, that culling uses the
// observer view instead, widened to cover the one frame it lags behind. The
// game's own pass does the work; nothing is drawn twice.
void publishCullingView(const ObserverDrawPose& pose, const al::CameraPoseUpdater& updater, float fovy) {
    const int next = sCullingView.load(std::memory_order_relaxed) == 0 ? 1 : 0;
    sCullingView.store(-1,std::memory_order_release);
    sCullingSeq[next].fetch_add(1,std::memory_order_acq_rel);
    struct SeqEnd { int i; ~SeqEnd() { sCullingSeq[i].fetch_add(1,std::memory_order_release); } } seqEnd{next};
    auto& out = sCullingViews[next];
    auto z = pose.position-pose.target;
    const float zLength = std::sqrt(z.x*z.x+z.y*z.y+z.z*z.z);
    if (!(zLength > 0.001f)) { sCullingView.store(-1,std::memory_order_release); return; }
    z *= 1.f/zLength;
    sead::Vector3f x{pose.up.y*z.z-pose.up.z*z.y,pose.up.z*z.x-pose.up.x*z.z,pose.up.x*z.y-pose.up.y*z.x};
    const float xLength = std::sqrt(x.x*x.x+x.y*x.y+x.z*x.z);
    if (!(xLength > 0.001f)) { sCullingView.store(-1,std::memory_order_release); return; }
    x *= 1.f/xLength;
    const sead::Vector3f y{z.y*x.z-z.z*x.y,z.z*x.x-z.x*x.z,z.x*x.y-z.y*x.x};
    const sead::Vector3f axes[3] = {x,y,z};
    for (int row = 0; row < 3; ++row) {
        const auto& a = axes[row];
        out.view.m[row][0] = a.x; out.view.m[row][1] = a.y; out.view.m[row][2] = a.z;
        out.view.m[row][3] = -(a.x*pose.position.x+a.y*pose.position.y+a.z*pose.position.z);
    }
    using ProjMtx = const sead::Matrix44f& (*)(const al::Projection*);
    auto projMtx = nativeFunction<ProjMtx>(sCode->cProjectionMatrix);
    if (!projMtx || !updater.mProjection) { sCullingView.store(-1,std::memory_order_release); return; }
    out.projection = projMtx(updater.mProjection);
    const float p11 = out.projection.m[1][1];
    const float tanHalf = fovy > 1.f ? std::tan(fovy*ObserverFollow::pi/360.f) : (p11 > 0.f ? 1.f/p11 : 0.f);
    if (!(tanHalf > 0.f) || !(p11 > 0.f)) { sCullingView.store(-1,std::memory_order_release); return; }
    const float scale = 1.f/(tanHalf*1.25f)/p11;
    out.projection.m[0][0] *= scale; out.projection.m[1][1] *= scale;
    sFrustumValid = sFrustum.build(out.view.m, out.projection.m);
    sCullingView.store(next,std::memory_order_release);
}
HkTrampoline sUpdateSubMeshHook = [](TrampolineStatic(), void* model) -> bool {
    LK_SCOPE(sUpdateSubMeshHook);
    const int index = sCullingView.load(std::memory_order_acquire);
    if (index < 0 || !model) return orig(model);
    const unsigned seq = sCullingSeq[index].load(std::memory_order_acquire);
    if (seq & 1) return orig(model);
    const CullingView local = sCullingViews[index];
    std::atomic_thread_fence(std::memory_order_acquire);
    if (sCullingSeq[index].load(std::memory_order_relaxed) != seq) return orig(model);
    auto* bytes = static_cast<std::uint8_t*>(model);
    const sead::Matrix34f* view; const sead::Matrix44f* projection;
    std::memcpy(&view,bytes+0x410,8); std::memcpy(&projection,bytes+0x420,8);
    const sead::Matrix34f* observerView = &local.view;
    const sead::Matrix44f* observerProjection = &local.projection;
    std::memcpy(bytes+0x410,&observerView,8); std::memcpy(bytes+0x420,&observerProjection,8);
    const bool result = orig(model);
    std::memcpy(bytes+0x410,&view,8); std::memcpy(bytes+0x420,&projection,8);
    return result;
};
}
// Called only by ObserverPrivateInput::install after ownership, bounds,
// overlap and empty-slot checks. The native getter verifies both writes.
static void setPrivateInput130(al::CameraDirector* director, const al::ICameraInput* input, s32 index) {
    std::memcpy(&director->mInputHolder->mInputs[index], &input, sizeof(input));
}

bool install130() {
    const auto* module = hk::ro::getMainModule();
    constexpr auto& table = ObserverCode::v130;
    if (!compat::isV130() || !module || !module->getBuildId() ||
        std::memcmp(module->getBuildId(), table.id, 16)) return false;
    auto* text = reinterpret_cast<std::uint8_t*>(module->text().start());
    if (!ObserverCode::matches(table, text, module->text().size())) return false;
    if (sUpdateSubMeshHook.installAtOffset(module, table.cUpdateSubMesh.offset).failed()) return false;

    sNative130 = {
        reinterpret_cast<ObserverNativeDirectorCtor>(text + table.directorCtor.offset),
        reinterpret_cast<ObserverNativeInputHolderCtor>(text + table.holderCtor.offset),
        setPrivateInput130,
        reinterpret_cast<ObserverNativeGetViewInput>(text + table.getInput.offset),
        reinterpret_cast<ObserverNativeCameraCreate>(text + table.create.offset),
    };
    sCode = &table;
    sLayout = &compat::layout130;
    ObserverPoser::shift = compat::layout130.CameraPoser_mPoserName - compat::layout100.CameraPoser_mPoserName;
    sSupported = true;
    return true;
}

void installCullingHook() {
    const auto* module = hk::ro::getMainModule();
    sSupported = module && module->isVersion("100");
    if (!nativeFunction<void*>(sCode->cUpdateSubMesh) || sUpdateSubMeshHook.installAtOffset(module,sCode->cUpdateSubMesh.offset).failed())
        Logger::log("Observer culling hook unavailable\n");
}
bool frameLogEnabled() { return sFrameLogEnabled.load(std::memory_order_relaxed); }
bool tasOnly() { return sTasOnly.load(std::memory_order_acquire); }
void setTasOnly(bool value) { sTasOnly.store(value,std::memory_order_release); }
bool statusOnScreen() { return sStatusOnScreen.load(std::memory_order_relaxed); }
void setStatusOnScreen(bool value) { sStatusOnScreen.store(value,std::memory_order_relaxed); }
void setFrameLogEnabled(bool value) { sFrameLogEnabled.store(value,std::memory_order_relaxed); }
bool enabled() { return sEnabled.load(std::memory_order_acquire); }
void setEnabled(bool value) { sCullingView.store(-1,std::memory_order_release); sEnabled.store(value,std::memory_order_release); sEpoch.fetch_add(1,std::memory_order_acq_rel); }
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
    case Status::TasIdle: return "Passthrough: TAS not running";
    default: return "Passthrough: scene unavailable";
    }
}
RemoveDraw originalRemoveDraw = nullptr, originalAddDraw = nullptr;

void onClipDraw(al::LiveActor* actor) {
    if (sStatus.load(std::memory_order_acquire) == Status::Following && enabled()) {
        const auto* flags = actor->getFlags();
        if (!flags->isDead) {
            const bool drawn = !flags->isModelHidden && (!sFrustumValid || observerVisible(actor));
            if (sClipped.retain(actor, drawn) && drawn) return;
        }
    }
    originalRemoveDraw(actor);
}

void resetScene() {
    clearClipped();
    sStatus.store(Status::Scene, std::memory_order_release);
    sCullingView.store(-1,std::memory_order_release); sSceneEpoch.fetch_add(1,std::memory_order_acq_rel);
    sEpoch.fetch_add(1,std::memory_order_acq_rel);
}
void update(al::Scene* scene) {
    LK_SCOPE(observerUpdate);
    if (sUpdateBusy.test_and_set(std::memory_order_acquire)) return;
    struct UpdateGuard { ~UpdateGuard() { sUpdateBusy.clear(std::memory_order_release); } } guard;
    auto epoch = sEpoch.load(std::memory_order_acquire);
    auto sceneEpoch = sSceneEpoch.load(std::memory_order_acquire);
    if (sCloneSceneEpoch != sceneEpoch) { sCloneSceneEpoch = sceneEpoch; sClones.clear(); sCloneLimitReported = false; sNativeActiveTicket = 0; sLastPoseValid = false; }
    if (sStateEpoch != epoch) {
        sStateEpoch = epoch; ObserverFollow::reset(sFollow); sInput.clear(); sReady.update(false); sLastPoser[0] = 0;
        sClones.forEach([](auto& entry) { entry.clone.started = false; });
        sNativeActiveTicket = 0;
    }
    if (!scene || scene != tryGetScene() || !scene->mIsAlive || !isInStageScene(scene)) { passthrough(Status::Scene); return; }
    auto* kit = scene->getLiveActorKit();
    auto* director = kit ? kit->getCameraDirector() : nullptr;
    logPoser(director,GameDataFunction::getCurrentStageName(scene));
    if (!enabled()) { passthrough(Status::Off); return; }
    // Manual play moves relative to the game camera, so the observer only replaces it during a TAS.
    if (tasOnly()) {
        auto* tas = STAS::instance();
        if (!tas || !tas->isRunning()) { passthrough(Status::TasIdle); return; }
    }
    if (freecamEnabled()) { passthrough(Status::Freecam); return; }
    if (al::isNerve(scene,&StageSceneNrvStagePause::sInstance)) { passthrough(Status::Paused); return; }
    auto* player = tryGetPlayerActorHakoniwa(scene);
    if (!player || rs::isPlayer2D(player)) { passthrough(Status::Player); return; }
    // During a demo (a moon get, a talk, ...) the observer keeps its own view and
    // still takes input; only a demo with no observer view yet (such as a stage
    // start) shows the TAS camera. The input is read from the physical pad and
    // moves only the observer's private camera, so the demo itself is unchanged.
    const bool demo = rs::isActiveDemo(player);
    if (demo && !sLastPoseValid) { passthrough(Status::Demo); return; }
    if (!director || !director->mPoseUpdaters || director->mCountCameraPoseUpdaters < 1) { passthrough(Status::Camera); return; }
    prepareNativeClone(director,sceneEpoch);
    auto* updater = director->mPoseUpdaters[0];
    if (!updater || !updater->mProjection) { passthrough(Status::Camera); return; }
    prepareInterpole(*updater,sceneEpoch);
    sampleObserverPhysicalInput(sInput);
    sInput.beginStep();
    sead::Vector2f stick; sInput.calcInputStick(&stick);
    ObserverFollow::Input input{stick.x,stick.y,sInput.isHoldSnapShotZoomIn(),sInput.isHoldSnapShotZoomOut(),false};
    ObserverCameraInput::Sample nativeInput;
    nativeInput.rightStick = {ObserverFollow::clamp(stick.x*sensitivity(),-1.f,1.f),ObserverFollow::clamp(stick.y*sensitivity(),-1.f,1.f)};
    nativeInput.zoomIn = input.zoomIn; nativeInput.zoomOut = input.zoomOut;
    nativeInput.resetRight = sInput.isTriggerReset();
    float fovy = -1.f;
    const ObserverDrawPose shown = sLastPoseValid ? sLastPose
        : ObserverDrawPose{updater->mLookAtCamera.mPos,updater->mLookAtCamera.mAt,updater->mLookAtCamera.mUp};
    const float shownFovy = sLastPoseValid && sLastFovy > 0.f ? sLastFovy : updater->mFovyDegree;
    std::uintptr_t usedTicket = 0;
    ObserverDrawPose outputPose{};
    const bool following = sReady.consecutive >= 10;
    bool native = following && updateNative(director,player,nativeInput,sInput.isTriggerReset(),demo,shown,shownFovy,outputPose,fovy,usedTicket);
    if (native) {
        sCollisionHold = 0;
    } else {
        // Keep the fallback follow on the native view so a switch to it is seamless.
        if (sNativeActiveTicket && sLastPoseValid && !sInput.isTriggerReset())
            ObserverFollow::initialize(sFollow,value(sLastPose.position),value(sLastPose.target));
        if (!sFollow.initialized || sInput.isTriggerReset())
            if (!ObserverFollow::initialize(sFollow,value(updater->mLookAtCamera.mPos),value(updater->mLookAtCamera.mAt))) { passthrough(Status::Camera); return; }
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
        outputPose = {vector(pose.eye),vector(pose.at),{0,1,0}};
        if (!following)
            native = updateNative(director,player,nativeInput,sInput.isTriggerReset(),demo,shown,shownFovy,outputPose,fovy,usedTicket);
    }
    const auto activeTicket = native ? usedTicket : 0;
    if (activeTicket != sNativeActiveTicket) {
        sNativeActiveTicket = activeTicket;
    }
    if (epoch != sEpoch.load(std::memory_order_acquire)) { passthrough(Status::Scene); return; }
    ObserverDrawMailbox::Snapshot snap{epoch,++sSequence,outputPose,fovy};
    sFrustumValid = false;
    if (sMailbox.tryPublish(snap)) {
        sLastPose = outputPose; sLastFovy = fovy; sLastPoseValid = true;
        setStatus(Status::Following);
        publishCullingView(outputPose,*updater,fovy);
        if (sFrustumValid) sClipped.update(64, observerVisible, originalAddDraw, originalRemoveDraw);
    }
    // Per-frame observer view for diagnosing visible jumps.
    if (frameLogEnabled()) {
        const auto d = outputPose.position-outputPose.target;
        char line[200];
        std::snprintf(line,sizeof(line),"OBSERVER_VIEW frame=%lld native=%d ticket=%lx stick=%.2f,%.2f yaw=%.1f pitch=%.1f dist=%.0f\n",
                      tasFrame(),native ? 1 : 0,(unsigned long)(reinterpret_cast<std::uintptr_t>(updater->mTicket)&0xffffff),stick.x,stick.y,
                      std::atan2(d.x,d.z)*180.f/ObserverFollow::pi,std::atan2(d.y,std::sqrt(d.x*d.x+d.z*d.z))*180.f/ObserverFollow::pi,
                      std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z));
        output(line);
    }
}
bool prepareDraw(Draw& out) {
    LK_SCOPE(prepareDraw);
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
