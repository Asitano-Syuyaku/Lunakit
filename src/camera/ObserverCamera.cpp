#include "camera/ObserverCamera.h"
#include "al/Library/Camera/CameraDirector.h"
#include "al/Library/Camera/CameraPoseUpdater.h"
#include "al/Library/Camera/CameraPoser.h"
#include "al/Library/Camera/CameraTicket.h"
#include "camera/ObserverDrawMailbox.h"
#include "camera/ObserverFollow.h"
#include "camera/ObserverPhysicalInput.h"
#include "al/Library/Collision/CollisionDirector.h"
#include "al/Library/Collision/CollisionPartsKeeperUtil.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/LiveActor/LiveActorKit.h"
#include "al/Library/Nerve/NerveUtil.h"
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
ObserverDrawMailbox sMailbox;
ObserverFollow::State sFollow;
ObserverFollow::ReadyGate sReady;
ObserverCameraInput sInput;
std::uint64_t sStateEpoch = 0, sSequence = 0;
std::atomic_flag sCollisionBusy = ATOMIC_FLAG_INIT;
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
void passthrough(Status status) {
    sReady.update(false);
    sInput.clear();
    setStatus(status);
}
ObserverFollow::Vec value(const sead::Vector3f& v) { return {v.x,v.y,v.z}; }
sead::Vector3f vector(ObserverFollow::Vec v) { return {v.x,v.y,v.z}; }

// 1.0.0 constructs a 512-entry, 0xa0-byte Arrow result pool followed by its
// pointer array. Validate the layout before snapshotting the complete pool.
bool arrow(PlayerActorHakoniwa* player, const sead::Vector3f& at, const sead::Vector3f& delta, bool& hit, float& distance) {
    auto* module = hk::ro::getMainModule();
    constexpr unsigned char id[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    if (!module || !module->isVersion("100") || !module->getBuildId() || std::memcmp(module->getBuildId(), id, sizeof(id))) return arrowFailure("unsupported build");
    auto base = module->text().start();
    auto address = base + 0x1dd9498;
    auto data = module->data();
    if (address < data.start() || address > data.end() || data.end()-address < sizeof(sRingBackup)) return arrowFailure("ring outside data");
    auto* ring = reinterpret_cast<unsigned char*>(address);
    std::uintptr_t entries = 0;
    std::uint32_t capacity = 0;
    std::memcpy(&entries,ring,8); std::memcpy(&capacity,ring+8,4);
    if (entries != address+0x18 || capacity != 512) return arrowFailure("unexpected ring layout");
    auto* director = player->getCollisionDirector();
    if (!director || !director->mStrikeArrowHitInfos) return arrowFailure("missing collision director or holder");
    auto* holder = reinterpret_cast<unsigned char*>(director->mStrikeArrowHitInfos);
    std::uint32_t count, max;
    std::uintptr_t pointers, pool;
    std::memcpy(&count,holder,4); std::memcpy(&max,holder+4,4);
    std::memcpy(&pointers,holder+8,8); std::memcpy(&pool,holder+16,8);
    if (max != 512 || count > max || !pool || pool > UINTPTR_MAX-0x15000 || pointers != pool+0x14000) return arrowFailure("unexpected result pool layout");
    if (sCollisionBusy.test_and_set(std::memory_order_acquire)) return arrowFailure("query busy");
    unsigned char savedHolder[0x20];
    std::memcpy(savedHolder,holder,sizeof(savedHolder));
    std::memcpy(sPoolBackup,reinterpret_cast<void*>(pool),sizeof(sPoolBackup));
    std::memcpy(sRingBackup,ring,sizeof(sRingBackup));
    auto* partsFilter = director->mCollisionPartsFilterBase;
    auto* triangleFilter = director->mTriangleFilterBase;
    sead::Vector3f hitPos;
    hit = alCollisionUtil::getFirstPolyOnArrow(player,&hitPos,nullptr,at,delta,nullptr,nullptr);
    if (hit) distance = ObserverFollow::length(value(hitPos-at));
    std::memcpy(reinterpret_cast<void*>(pool),sPoolBackup,sizeof(sPoolBackup));
    std::memcpy(holder,savedHolder,sizeof(savedHolder));
    std::memcpy(ring,sRingBackup,sizeof(sRingBackup));
    director->mCollisionPartsFilterBase = partsFilter;
    director->mTriangleFilterBase = triangleFilter;
    if (std::memcmp(holder,savedHolder,sizeof(savedHolder)) || std::memcmp(reinterpret_cast<void*>(pool),sPoolBackup,sizeof(sPoolBackup)) ||
        std::memcmp(ring,sRingBackup,sizeof(sRingBackup)) || director->mCollisionPartsFilterBase != partsFilter || director->mTriangleFilterBase != triangleFilter)
        ++sRestoreMismatches;
    if (!sReported || sRestoreMismatches) {
        Logger::log("Observer collision restore mismatches: %u\n",sRestoreMismatches);
        sReported = true;
    }
    sCollisionBusy.clear(std::memory_order_release);
    if (sArrowFailure) {
        char line[128];
        std::snprintf(line,sizeof(line),"OBSERVER_COLLISION frame=%lld reason=ready\n",tasFrame());
        output(line);
        sArrowFailure = nullptr;
    }
    return true;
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
void resetScene() { sEpoch.fetch_add(1,std::memory_order_acq_rel); }
void update(al::Scene* scene) {
    auto epoch = sEpoch.load(std::memory_order_acquire);
    if (sStateEpoch != epoch) { sStateEpoch = epoch; ObserverFollow::reset(sFollow); sInput.clear(); sReady.update(false); sLastPoser[0] = 0; }
    if (!scene || scene != tryGetScene() || !scene->mIsAlive || !isInStageScene(scene)) { passthrough(Status::Scene); return; }
    auto* kit = scene->getLiveActorKit();
    auto* director = kit ? kit->getCameraDirector() : nullptr;
    logPoser(director);
    if (!enabled()) { passthrough(Status::Off); return; }
    if (freecamEnabled()) { passthrough(Status::Freecam); return; }
    if (al::isNerve(scene,&StageSceneNrvStagePause::sInstance)) { passthrough(Status::Paused); return; }
    auto* player = tryGetPlayerActorHakoniwa(scene);
    if (!player || rs::isPlayer2D(player)) { passthrough(Status::Player); return; }
    if (rs::isActiveDemo(player)) { passthrough(Status::Demo); return; }
    if (!director || !director->mPoseUpdaters || director->mCountCameraPoseUpdaters < 1) { passthrough(Status::Camera); return; }
    auto* updater = director->mPoseUpdaters[0];
    if (!updater || !updater->mProjection) { passthrough(Status::Camera); return; }
    auto* manager = DevGuiManager::instance();
    if (manager && manager->isMenuActive()) sInput.clear();
    else sampleObserverPhysicalInput(sInput);
    sInput.beginStep();
    if (!sFollow.initialized || sInput.isTriggerReset())
        if (!ObserverFollow::initialize(sFollow,value(updater->mLookAtCamera.mPos),value(updater->mLookAtCamera.mAt))) { passthrough(Status::Camera); return; }
    sead::Vector2f stick; sInput.calcInputStick(&stick);
    ObserverFollow::Input input{stick.x,stick.y,sInput.isHoldSnapShotZoomIn(),sInput.isHoldSnapShotZoomOut(),false};
    auto playerPos = value(al::getTrans(player));
    auto target = ObserverFollow::desired(sFollow,playerPos,input,sensitivity());
    sead::Vector3f ceilingOrigin{playerPos.x,playerPos.y+30.f,playerPos.z};
    bool ceilingHit = false; float ceilingDistance = 0;
    if (!arrow(player,ceilingOrigin,{0.f,70.f,0.f},ceilingHit,ceilingDistance)) { passthrough(Status::Collision); return; }
    if (ceilingHit) {
        float y = ObserverFollow::targetHeight(playerPos.y,true,ceilingDistance);
        target.eye.y += y-target.at.y;
        target.at.y = y;
    }
    auto at = vector(target.at), delta = vector(target.eye)-at;
    bool hit = false; float distance = 0;
    if (!arrow(player,at,delta,hit,distance)) { passthrough(Status::Collision); return; }
    auto pose = ObserverFollow::resolve(sFollow,target,hit,distance);
    if (epoch != sEpoch.load(std::memory_order_acquire)) { passthrough(Status::Scene); return; }
    if (!sReady.update(true)) { setStatus(Status::Waiting); return; }
    ObserverDrawMailbox::Snapshot snap{epoch,++sSequence,{vector(pose.eye),vector(pose.at),{0,1,0}}};
    if (sMailbox.tryPublish(snap)) setStatus(Status::Following);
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
    out = {director->mSceneCameraInfo,director->mPoseUpdaters[0],snap.pose};
    return true;
}
}
