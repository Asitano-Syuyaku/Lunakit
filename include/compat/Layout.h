#pragma once

#include "compat/GameVersion.h"

namespace compat {

// N1 の実機欄は純正 1.3.0 の観測。Absent は旧版に存在しない末尾枠。
// transitionNerve は遷移先の一時保存。現在値は Scene+8 の Keeper から取得。
// nativeSize は純正サイズ。C2 の全確保変更後のみ同位置に独自状態を置ける。
struct Layout {
    static constexpr uint32_t Absent = 0xffffffff;
    uint32_t StageScene_mCostumeName;
    uint32_t StageScene_mGameDataHolder;
    uint32_t StageScene_mStageSceneLayout;
    uint32_t StageScene_transitionNerve;
    uint32_t StageScene_mShoppingWatcherGroup;
    uint32_t StageScene_mAudioSystemPauseController;
    uint32_t StageSceneStatePauseMenu_mStateOption;
    uint32_t StageSceneStatePauseMenu_mGameDataHolderAccessor;
    uint32_t StageSceneStatePauseMenu_mStageSceneLayout;
    uint32_t HakoniwaSequence_mStageName;
    uint32_t HakoniwaSequence_mNextScenarioNum;
    uint32_t HakoniwaSequence_mCostumeName;
    uint32_t HakoniwaSequence_mIsKidsMode;
    uint32_t StageScene_nativeSize;
    uint32_t CameraPoser_mPoserName;
    uint32_t CameraPoser_mActiveState;
    uint32_t CameraPoser_mEye;
    uint32_t CameraPoser_mAt;
    uint32_t CameraPoser_mUp;
    uint32_t CameraPoser_mFovyDegree;
    uint32_t CameraPoser_mNearClipDistance;
    uint32_t CameraPoser_mViewMtx;
    uint32_t CameraPoser_mArrowCollider;
    uint32_t CameraPoser_mSnapShotCtrl;
    uint32_t GameDataHolder_mWorldList;
    // GameDataHolder::startStage / GameDataFile::changeNextStage and enteredStage.
    uint32_t GameDataHolder_mTempSaveData;
    // Runtime "scenario start camera already played" bytes (16, not in the save).
    uint32_t GameDataHolder_mScenarioCameraPlayed;
    uint32_t GameDataHolder_mSequenceInfo;
    uint32_t Scene_mAudioDirector;
    uint32_t Sequence_mAudioDirector;
    uint32_t GameDataFile_mPlayerStartId;
    uint32_t GameDataFile_mReturnId;
    uint32_t GameDataFile_mCheckpointName;
    uint32_t GameDataFile_mCheckpointStage;
    uint32_t GameDataFile_mPrevStageName;
    uint32_t GameDataFile_mCheckpointWarpObjId;
    uint32_t GameDataFile_mStartedObj;
    uint32_t GameDataFile_mScenarios;
    uint32_t GameDataFile_mNextWorldId;
    uint32_t GameDataFile_mPrevWorldId;
    uint32_t GameDataFile_mRestartPoint;
    uint32_t GameDataFile_mCurrentWorldId;
    uint32_t GameDataFile_mWorldWarp;
    uint32_t GameDataFile_mAlreadyWarp;
    uint32_t GameDataFile_mReturnToHome;
    uint32_t GameDataFile_mAwardSpecial;
    uint32_t GameDataFile_mWorldWarpHole;
    uint32_t GameDataFile_mIsEnterStageFirst;
    uint32_t GameDataFile_mIsWarpCheckpoint;
    uint32_t GameDataFile_mScenarioNoPlacement;
    uint32_t GameDataFile_mScenarioOverride;
    uint32_t GameDataFile_mChangeStageInfo;
    uint32_t GameDataFile_mRaceType;
    uint32_t GameDataFile_mMissRestart;
    uint32_t GameDataFile_mShopShineNum;
    uint32_t GameDataFile_mShineNum;
    uint32_t GameDataFile_mHintList;
    uint32_t GameDataFile_mShopTalkData;
    uint32_t ShopTalkData_mShowNewItemMoonNumCount;
    uint32_t GameDataFile_mWorldWarpTalkData;
    uint32_t GameDataFile_mGameProgressData;
    uint32_t GameDataFile_mCurrentCostumeName;
    uint32_t GameDataFile_mCurrentCapName;
    uint32_t GameDataFile_mIsKidsMode;
    uint32_t GameDataFile_mGameDataHolder;
    uint32_t GameDataFile_mPlayerHitPointData;
    uint32_t StageScene_NpcEventDirector;
    uint32_t StageScene_updateEndUnknown;
    uint32_t StageScene_ChromakeyDrawer;
    uint32_t StageScene_htmlViewerCandidate;
    uint32_t StageScene_ProjectNfpDirector;
    uint32_t StageScene_HelpAmiiboDirector;
    uint32_t ControllerMgr_sInstance;
    uint32_t PrimitiveRenderer_sInstance;
    uint32_t PrimitiveDrawMgrNvn_sInstance;
    uint32_t CameraDirector_size;
    uint32_t CameraPoser_scene;
    uint32_t CameraPoser_view;
    uint32_t CameraPoser_flag;
    uint32_t CameraPoser_vertical;
    uint32_t CameraPoser_swing;
    uint32_t ArrowRing_mainOffset;
    uint32_t HeapMgr_sInstancePtr;
    uint32_t PadGyroAddon_mGyroStatus;

    static constexpr Layout make(bool v130);
};

constexpr Layout Layout::make(bool v130) {
    return {
        .StageScene_mCostumeName = v130 ? 0x228u : 0x218u, // N1:4 実機未
        .StageScene_mGameDataHolder = v130 ? 0x2e0u : 0x2d0u, // N1:5 実機済み
        .StageScene_mStageSceneLayout = v130 ? 0x308u : 0x2f8u, // N1:6 実機未
        .StageScene_transitionNerve = v130 ? 0x3d0u : 0x3b8u, // N1:7 実機未
        // StageScene::init stores the group before placing SceneWatchObjList/ShoppingWatcher.
        .StageScene_mShoppingWatcherGroup = v130 ? 0x390u : 0x380u,
        .StageScene_mAudioSystemPauseController = v130 ? 0x3d8u : 0x3c0u, // N1:8 実機済み
        .StageSceneStatePauseMenu_mStateOption = v130 ? 0x78u : 0x70u, // N1:10 実機未
        .StageSceneStatePauseMenu_mGameDataHolderAccessor = v130 ? 0xb0u : 0xa8u, // N1:11 実機未
        .StageSceneStatePauseMenu_mStageSceneLayout = v130 ? 0xd8u : 0xd0u, // N1:12 実機未
        .HakoniwaSequence_mStageName = v130 ? 0x118u : 0x108u, // N1:19 実機未
        .HakoniwaSequence_mNextScenarioNum = v130 ? 0x1b0u : 0x1a0u, // N1:20 実機未
        .HakoniwaSequence_mCostumeName = v130 ? 0x2c0u : 0x2b0u, // N1:21 実機未
        .HakoniwaSequence_mIsKidsMode = v130 ? 0x420u : 0x410u, // N1:22 実機未
        .StageScene_nativeSize = v130 ? 0x4f0u : 0x4c0u, // N1:35 未 → M6 実機確認済み（確保引数）
        .CameraPoser_mPoserName = v130 ? 0x38u : 0x30u, // N1:65 実機未
        .CameraPoser_mActiveState = v130 ? 0x40u : 0x38u, // N1:66 実機未
        .CameraPoser_mEye = v130 ? 0x44u : 0x3cu, // N1:67 実機未
        .CameraPoser_mAt = v130 ? 0x50u : 0x48u, // N1:68 実機未
        .CameraPoser_mUp = v130 ? 0x5cu : 0x54u, // N1:69 実機未
        .CameraPoser_mFovyDegree = v130 ? 0x68u : 0x60u, // N1:70 実機済み
        .CameraPoser_mNearClipDistance = v130 ? 0x6cu : 0x64u, // N1:71 実機未
        .CameraPoser_mViewMtx = v130 ? 0x70u : 0x68u, // N1:72 実機未
        .CameraPoser_mArrowCollider = v130 ? 0xd8u : 0xd0u, // N1:73 実機未
        .CameraPoser_mSnapShotCtrl = v130 ? 0x110u : 0x108u, // N1:81 実機未
        .GameDataHolder_mWorldList = v130 ? 0x1a0u : 0x190u, // N1:95 実機未
        .GameDataHolder_mTempSaveData = v130 ? 0xb8u : 0xa8u,
        // resetScenarioStartCamera: 1.3.0 0x4db700 ldr x8,[x0,#0xe8]; 1.0.0 0x52fd58 ldr x8,[x0,#0xd8].
        .GameDataHolder_mScenarioCameraPlayed = v130 ? 0xe8u : 0xd8u,
        // rs::setShopStatusNone: 1.3.0 0x4b3db0 ldr x8,[x8,#616]; 1.0.0 0x50e2ac ldr x8,[x8,#600].
        .GameDataHolder_mSequenceInfo = v130 ? 0x268u : 0x258u,
        // HakoniwaSequence::exePlayStage procForRestart call: Scene+0xc0, Sequence+0x90 on both.
        .Scene_mAudioDirector = 0xc0u,
        .Sequence_mAudioDirector = 0x90u,
        .GameDataFile_mPlayerStartId = v130 ? 0x30u : 0x30u,
        .GameDataFile_mReturnId = v130 ? 0x160u : 0x160u,
        .GameDataFile_mCheckpointName = v130 ? 0x1f8u : 0x1f8u,
        .GameDataFile_mCheckpointStage = v130 ? 0x290u : 0x290u,
        .GameDataFile_mPrevStageName = v130 ? 0x3c0u : 0x3c0u,
        .GameDataFile_mCheckpointWarpObjId = v130 ? 0x490u : 0x490u,
        .GameDataFile_mStartedObj = v130 ? 0x5c0u : 0x5c0u,
        .GameDataFile_mScenarios = v130 ? 0x7e0u : 0x7d8u,
        .GameDataFile_mNextWorldId = v130 ? 0x81cu : 0x810u,
        .GameDataFile_mPrevWorldId = v130 ? 0x820u : 0x814u,
        .GameDataFile_mRestartPoint = v130 ? 0x950u : 0x908u,
        .GameDataFile_mCurrentWorldId = v130 ? 0xa38u : 0x9f0u,
        .GameDataFile_mWorldWarp = v130 ? 0xa40u : 0x9f8u,
        .GameDataFile_mAlreadyWarp = v130 ? 0x689u : 0x691u,
        .GameDataFile_mReturnToHome = v130 ? 0xa44u : 0x9fcu,
        .GameDataFile_mAwardSpecial = v130 ? 0xa45u : 0x9fdu,
        .GameDataFile_mWorldWarpHole = v130 ? 0xa46u : 0x9feu,
        .GameDataFile_mIsEnterStageFirst = v130 ? 0xa50u : 0xa08u,
        .GameDataFile_mIsWarpCheckpoint = v130 ? 0xa52u : 0xa0au,
        .GameDataFile_mScenarioNoPlacement = v130 ? 0xa6cu : 0xa24u,
        .GameDataFile_mScenarioOverride = v130 ? 0xa70u : 0xa28u,
        .GameDataFile_mChangeStageInfo = v130 ? 0xa78u : 0xa30u,
        .GameDataFile_mRaceType = v130 ? 0xa8cu : 0xa44u,
        .GameDataFile_mMissRestart = v130 ? 0xb80u : 0xb38u,
        // Verified on 1.0.0 & 1.3.0 GameDataFile::tryReadByamlData / tryWriteByByaml.
        .GameDataFile_mShopShineNum = 0x18u,
        .GameDataFile_mShineNum = v130 ? 0x8a0u : 0x858u,
        .GameDataFile_mHintList = v130 ? 0x9e8u : 0x9a0u,
        .GameDataFile_mShopTalkData = v130 ? 0xaa8u : 0xa60u,
        // ShopTalkData::write: 1.3.0 0x4e918c ldr w8,[x20,#56]; 1.0.0 0x53ca80 +0x30.
        .ShopTalkData_mShowNewItemMoonNumCount = v130 ? 0x38u : 0x30u,
        .GameDataFile_mWorldWarpTalkData = v130 ? 0x690u : 0x698u,
        .GameDataFile_mGameProgressData = v130 ? 0x6a0u : 0x6a8u, // N1:97 実機未
        .GameDataFile_mCurrentCostumeName = v130 ? 0x718u : 0x710u, // N1:98 実機未
        .GameDataFile_mCurrentCapName = v130 ? 0x770u : 0x768u, // N1:99 実機未
        .GameDataFile_mIsKidsMode = v130 ? 0x830u : 0x828u, // N1:100 実機未
        .GameDataFile_mGameDataHolder = v130 ? 0x898u : 0x850u, // N1:101 実機未
        .GameDataFile_mPlayerHitPointData = v130 ? 0x8a8u : 0x860u, // N1:107 実機済み
        .StageScene_NpcEventDirector = v130 ? 0x4c0u : Absent, // N1:136 実機済み
        .StageScene_updateEndUnknown = v130 ? 0x4c8u : Absent, // N1:137 実機済み
        .StageScene_ChromakeyDrawer = v130 ? 0x4d0u : Absent, // N1:138 実機済み
        .StageScene_htmlViewerCandidate = v130 ? 0x4d8u : 0x4a8u, // N1:139 実機済み
        .StageScene_ProjectNfpDirector = v130 ? 0x4e0u : 0x4b0u, // N1:140 実機済み
        .StageScene_HelpAmiiboDirector = v130 ? 0x4e8u : 0x4b8u, // N1:141 実機済み
        .ControllerMgr_sInstance = v130 ? 0x14ae758u : 0x2474178u, // N1:145 未 → M4・M6 実機確認済み（論理port未検証）
        .PrimitiveRenderer_sInstance = v130 ? 0x14ae7f8u : 0x2474208u, // N1:157 実機済み
        .PrimitiveDrawMgrNvn_sInstance = v130 ? 0x14ade08u : 0x2473818u, // N1:158 実機済み
        .CameraDirector_size = v130 ? 0xb0u : 0xa8u, // N1:174 実機未
        .CameraPoser_scene = v130 ? 0xa8u : 0xa0u, // N1:193 実機未
        .CameraPoser_view = v130 ? 0xb0u : 0xa8u, // N1:194 実機未
        .CameraPoser_flag = v130 ? 0xb8u : 0xb0u, // N1:195 実機未
        .CameraPoser_vertical = v130 ? 0xc0u : 0xb8u, // N1:196 実機未
        .CameraPoser_swing = v130 ? 0xd0u : 0xc8u, // N1:197 実機未
        .ArrowRing_mainOffset = v130 ? 0x12dfd48u : 0x1dd9498u, // N1:281 実機未
        .HeapMgr_sInstancePtr = v130 ? 0x14ae098u : 0x2473aa8u, // N1:288 実機未
        .PadGyroAddon_mGyroStatus = v130 ? 0x29u : 0x28u, // N1:294 実機未
    };
}

inline constexpr Layout layout100 = Layout::make(false);
inline constexpr Layout layout130 = Layout::make(true);

// 起動時に一度だけ呼び、戻り値を保持する。各参照は固定位置からの
// オフセット読出しとレジスタ相対アクセスだけで、版判定も検索も不要。
inline const Layout* selectLayout() {
    switch (gameVersion()) {
    case GameVersion::V100: return &layout100;
    case GameVersion::V130: return &layout130;
    default: return nullptr;
    }
}

} // namespace compat
