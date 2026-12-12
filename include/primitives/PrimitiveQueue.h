
/*
    - Primitive Queue -

    This system is a simplification of sead's Primitive Renderer class, allowing pushing various objects to
    the list of objects to rendered that frame using primitive shapes.

    For more information about this class, read the docs:
    https://github.com/Amethyst-szs/smo-lunakit/wiki/Code-Documentation#primitives
*/

#pragma once

#include "sead/container/seadPtrArray.h"
#include "sead/heap/seadHeap.h"

#include "primitives/PrimitiveTypes.h"

#include <utility>

namespace al { class Scene; }
namespace agl { class DrawContext; }

class PrimitiveQueue {
public:
    PrimitiveQueue(sead::Heap* heap);

    void render();

    bool isFull() const { return mRenderQueue.isFull(); }

    void pushPoint(sead::Vector3f trans, float size, sead::Color4f col) {
        push<PrimitiveTypePoint>(trans, size, col);
    }

    void pushLine(sead::Vector3f point1, sead::Vector3f point2, sead::Color4f col) {
        push<PrimitiveTypeLine>(point1, point2, col, 0.f, 0.f);
    }

    void pushLine(sead::Vector3f point1, sead::Vector3f point2, sead::Color4f col, float size) {
        push<PrimitiveTypeLine>(point1, point2, col, size, size);
    }

    void pushLine(sead::Vector3f point1, sead::Vector3f point2, sead::Color4f col, float size1, float size2) {
        push<PrimitiveTypeLine>(point1, point2, col, size1, size2);
    }

    void pushAxis(sead::Vector3f trans, float size) {
        push<PrimitiveTypeAxis>(trans, size);
    }

    void pushBox(sead::Vector3f pos, float size, sead::Color4f frame, sead::Color4f fill) {
        push<PrimitiveTypeBox>(pos, sead::Vector3f{size, size, size}, frame, fill);
    }

    void pushArea(const char* gName, sead::Color4f frame, sead::Color4f fill) {
        push<PrimitiveTypeArea>(gName, frame, fill);
    }

    void pushTriangle(al::Triangle tri, sead::Color4f color) {
        push<PrimitiveTypeTriangle>(tri, color);
    }

    void pushHitSensor(al::HitSensor* sensor, float opacity) {
        push<PrimitiveTypeHitSensor>(sensor, opacity);
    }

    void pushHitSensorKeeper(al::HitSensorKeeper* sensorKeep, HitSensorRenderTypes sensorTypes, float opacity) {
        push<PrimitiveTypeHitSensorKeeper>(sensorKeep, sensorTypes, opacity, -1);
    }

    void pushHitSensorKeeper(al::HitSensorKeeper* sensorKeep, HitSensorRenderTypes sensorTypes, float opacity, int sensorIdx) {
        push<PrimitiveTypeHitSensorKeeper>(sensorKeep, sensorTypes, opacity, sensorIdx);
    }

    void pushBezierCurve(al::BezierCurve* curve, u32 percision, sead::Color4f color) {
        push<PrimitiveTypeBezierCurve>(curve, percision, color);
    }

    void pushRail(const al::Rail* rail, u32 percision, sead::Color4f color) {
        push<PrimitiveTypeRail>(const_cast<al::Rail*>(rail), percision, color);
    }

private:
    template <bool V130> static void drawEntries(PrimitiveQueue& queue, al::Scene* scene, agl::DrawContext* context);
    decltype(&drawEntries<false>) mDrawEntries;

    template <class T, class... Args>
    void push(Args&&... args) {
        if (mRenderQueue.isFull())
            return;
        auto* entry = new (mHeap) T(std::forward<Args>(args)...);
        if (!mRenderQueue.pushBack(entry))
            delete entry;
    }

    void emptyQueue();

    sead::Heap* mHeap = nullptr;
    sead::PtrArray<PrimitiveTypeBase> mRenderQueue;

    const int mMaxQueueSize = 0x400;
};
