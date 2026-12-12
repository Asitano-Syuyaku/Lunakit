#pragma once

#include "camera/ObserverPrivateClone.h"
#include "al/Library/Camera/CameraViewInfo.h"
#include "al/Library/Camera/CameraViewFlag.h"
#include "al/Library/Projection/Projection.h"
#include "al/Library/Projection/OrthoProjectionInfo.h"
#include <cstdint>
#include <cstring>
#include <new>
#include "camera/ObserverCode.h"

// Private view storage is scene-owned and must never be registered with the
// game's SceneCameraInfo. It must outlive the poser which receives it.
struct ObserverPrivateView {
    sead::LookAtCamera* camera = nullptr;
    al::Projection* projection = nullptr;
    al::CameraViewFlag* flag = nullptr;
    al::OrthoProjectionInfo* ortho = nullptr;
    al::CameraViewInfo* view = nullptr;
};

inline bool prepareObserverPrivateView(ObserverPrivateView& out, const al::CameraPoseUpdater& primary,
                                       const std::uint8_t* text, std::size_t textSize,
                                       ObserverPrivateAllocate allocate, void* heap,
                                       const ObserverCode::Table& table = ObserverCode::v100) {
    const auto& look = table.cLookAtCtor;
    const auto& viewSite = table.viewCtor;
    if (!text || !allocate || !heap || !primary.mProjection || !primary.mViewInfo || !primary.mViewFlag ||
        textSize < viewSite.offset + 16 || textSize < look.offset + 16) return false;
    if (std::memcmp(text+look.offset,look.bytes,16) || std::memcmp(text+viewSite.offset,viewSite.bytes,16)) return false;
    auto* camera = static_cast<sead::LookAtCamera*>(allocate(heap,sizeof(sead::LookAtCamera),alignof(sead::LookAtCamera)));
    auto* projection = static_cast<al::Projection*>(allocate(heap,sizeof(al::Projection),alignof(al::Projection)));
    auto* flag = static_cast<al::CameraViewFlag*>(allocate(heap,sizeof(al::CameraViewFlag),alignof(al::CameraViewFlag)));
    auto* ortho = static_cast<al::OrthoProjectionInfo*>(allocate(heap,sizeof(al::OrthoProjectionInfo),alignof(al::OrthoProjectionInfo)));
    auto* view = static_cast<al::CameraViewInfo*>(allocate(heap,sizeof(al::CameraViewInfo),alignof(al::CameraViewInfo)));
    if (!camera || !projection || !flag || !ortho || !view) return false;
    using LookCtor = void (*)(sead::LookAtCamera*,const sead::Vector3f&,const sead::Vector3f&,const sead::Vector3f&);
    using ViewCtor = void (*)(al::CameraViewInfo*,s32,const sead::LookAtCamera&,const al::Projection&,
                              const al::CameraViewFlag&,const al::OrthoProjectionInfo&);
    reinterpret_cast<LookCtor>(const_cast<std::uint8_t*>(text+look.offset))(camera,primary.mLookAtCamera.mPos,primary.mLookAtCamera.mAt,primary.mLookAtCamera.mUp);
    ::new (projection) al::Projection();
    projection->copyFrom(*primary.mProjection);
    ::new (flag) al::CameraViewFlag(*primary.mViewFlag);
    ::new (ortho) al::OrthoProjectionInfo(primary.mOrthoProjectionInfo ? *primary.mOrthoProjectionInfo : al::OrthoProjectionInfo{});
    reinterpret_cast<ViewCtor>(const_cast<std::uint8_t*>(text+viewSite.offset))(view,1,*camera,*projection,*flag,*ortho);
    view->isValid = primary.mViewInfo->isValid;
    view->isFirstCalc = primary.mViewInfo->isFirstCalc;
    view->isActiveInterpole = primary.mViewInfo->isActiveInterpole;
    out = {camera,projection,flag,ortho,view};
    return true;
}
