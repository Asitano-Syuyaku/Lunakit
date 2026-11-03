#pragma once

#include "camera/ObserverPrivateClone.h"
#include "al/Library/Camera/CameraViewInfo.h"
#include "al/Library/Camera/CameraViewFlag.h"
#include "al/Library/Projection/Projection.h"
#include "al/Library/Projection/OrthoProjectionInfo.h"
#include <cstdint>
#include <cstring>
#include <new>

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
                                       ObserverPrivateAllocate allocate, void* heap) {
    if (!text || !allocate || !heap || !primary.mProjection || !primary.mViewInfo || !primary.mViewFlag ||
        textSize < 0x83fea4 + 16 || textSize < 0x75c144 + 16) return false;
    constexpr std::uint8_t lookCtor[] = {0xf6,0x57,0xbd,0xa9,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
    constexpr std::uint8_t viewCtor[] = {0xe8,0x03,0x00,0x32,0x01,0x00,0x00,0xb9,0x1f,0x18,0x00,0x39,0x08,0x10,0x00,0x39};
    if (std::memcmp(text+0x75c144,lookCtor,sizeof(lookCtor)) || std::memcmp(text+0x83fea4,viewCtor,sizeof(viewCtor))) return false;
    auto* camera = static_cast<sead::LookAtCamera*>(allocate(heap,sizeof(sead::LookAtCamera),alignof(sead::LookAtCamera)));
    auto* projection = static_cast<al::Projection*>(allocate(heap,sizeof(al::Projection),alignof(al::Projection)));
    auto* flag = static_cast<al::CameraViewFlag*>(allocate(heap,sizeof(al::CameraViewFlag),alignof(al::CameraViewFlag)));
    auto* ortho = static_cast<al::OrthoProjectionInfo*>(allocate(heap,sizeof(al::OrthoProjectionInfo),alignof(al::OrthoProjectionInfo)));
    auto* view = static_cast<al::CameraViewInfo*>(allocate(heap,sizeof(al::CameraViewInfo),alignof(al::CameraViewInfo)));
    if (!camera || !projection || !flag || !ortho || !view) return false;
    using LookCtor = void (*)(sead::LookAtCamera*,const sead::Vector3f&,const sead::Vector3f&,const sead::Vector3f&);
    using ViewCtor = void (*)(al::CameraViewInfo*,s32,const sead::LookAtCamera&,const al::Projection&,
                              const al::CameraViewFlag&,const al::OrthoProjectionInfo&);
    reinterpret_cast<LookCtor>(const_cast<std::uint8_t*>(text+0x75c144))(camera,primary.mLookAtCamera.mPos,primary.mLookAtCamera.mAt,primary.mLookAtCamera.mUp);
    ::new (projection) al::Projection();
    projection->copyFrom(*primary.mProjection);
    ::new (flag) al::CameraViewFlag(*primary.mViewFlag);
    ::new (ortho) al::OrthoProjectionInfo(primary.mOrthoProjectionInfo ? *primary.mOrthoProjectionInfo : al::OrthoProjectionInfo{});
    reinterpret_cast<ViewCtor>(const_cast<std::uint8_t*>(text+0x83fea4))(view,1,*camera,*projection,*flag,*ortho);
    view->isValid = primary.mViewInfo->isValid;
    view->isFirstCalc = primary.mViewInfo->isFirstCalc;
    view->isActiveInterpole = primary.mViewInfo->isActiveInterpole;
    out = {camera,projection,flag,ortho,view};
    return true;
}
