#pragma once

#ifdef LUNAKIT_PROFILE
namespace lkProfile {
#define LK_POINTS(X) \
    X(ButtonMotionRollHook) \
    X(CheckpointWarpHook) \
    X(CollisionDrawer_draw) \
    X(ControlHook) \
    X(DevGuiManager_update) \
    X(DevGuiManager_updateDisplay) \
    X(DisableMoonLockHook) \
    X(DrawMainHook) \
    X(GreyShineRefreshHook) \
    X(InfoProviderBase_display) \
    X(NoDamageHook) \
    X(NoclipMovementHook) \
    X(PrimitiveQueue_render) \
    X(RunTasHook) \
    X(RunTasHookScene) \
    X(STAS_advanceControllers) \
    X(STAS_captureCheckpoint) \
    X(STAS_exeUpdate) \
    X(STAS_finishFrame) \
    X(STAS_prepareFrame) \
    X(STAS_resolvePendingStart) \
    X(SaveHook) \
    X(SceneEndInitHook) \
    X(ShadowUpdateHook) \
    X(ShineRefreshHook) \
    X(StageSceneInitHook) \
    X(UpdateLunaKit) \
    X(UpdateLunaKit130) \
    X(WindowTAS_fileMonitor) \
    X(draw) \
    X(drawCollision130) \
    X(drawMainHook) \
    X(getPlayerViewMtxHook) \
    X(inputHookAccel) \
    X(inputHookCont) \
    X(inputHookGyro) \
    X(observerCameraColliderCallback) \
    X(observerCameraExecuteCallback) \
    X(observerCollisionExecuteCallback) \
    X(observerE3DeleteSceneCallback) \
    X(observerE3DeleteStateCallback) \
    X(observerE3DestroyStateCallback) \
    X(observerE3SequenceDestructorCallback) \
    X(observerHakoniwaDeleteSceneCallback) \
    X(observerHakoniwaDeleteStateCallback) \
    X(observerHakoniwaPrepareCallback) \
    X(observerHakoniwaSequenceDestructorCallback) \
    X(observerStageNormalDestructorCallback) \
    X(observerStageSceneDeleteCallback) \
    X(observerUpdate) \
    X(prepareDraw) \
    X(runTas) \
    X(runTasUpdates) \
    X(sUpdateSubMeshHook) \
    X(CategoryInfScene_updateCatDisplay) \
    X(CategoryInfInput_updateCatDisplay) \
    X(CategoryInfSequence_updateCatDisplay) \
    X(CategoryInfPlayer_updateCatDisplay) \
    X(CategoryInfPlayer_updateCat) \
    X(CategoryInfStats_updateCatDisplay) \
    X(CategoryInfCappy_updateCatDisplay) \
    X(CategoryInfSensors_updateCatDisplay) \
    X(HomeMenuPrims_updateMenu) \
    X(HomeMenuPrims_renderHitSensorCategory) \
    X(CategoryActorList_updateCat) \
    X(CategoryActorList_updateCatDisplay) \
    X(DemoSkip)

#define LK_ID(name) name,
enum class Point { LK_POINTS(LK_ID) Count };
#undef LK_ID

struct Scope {
    Point point;
    unsigned long long start;
    explicit Scope(Point p);
    ~Scope();
};
struct Frame { ~Frame(); };
}
#define LK_SCOPE(name) lkProfile::Scope lkTimer(lkProfile::Point::name)
#define LK_FRAME(name) lkProfile::Frame lkFrame; LK_SCOPE(name)
#else
#define LK_SCOPE(name)
#define LK_FRAME(name)
#endif
