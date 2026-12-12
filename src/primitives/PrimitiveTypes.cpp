#include "primitives/PrimitiveTypes.h"

#include "compat/v130/Reimpl.h"

#include "al/Library/Area/AreaObj.h"
#include "al/Library/Area/AreaObjDirector.h"
#include "al/Library/Area/AreaObjGroup.h"
#include "al/Library/Area/AreaObjUtil.h"
#include "al/Library/Area/AreaShape.h"
#include "al/Library/Base/StringUtil.h"
#include "al/Library/HitSensor/HitSensorKeeper.h"
#include "al/Library/LiveActor/ActorSensorUtil.h"
#include "al/Library/LiveActor/LiveActorKit.h"
#include "al/Project/HitSensor/HitSensor.h"

#include "helpers/GetHelper.h"

namespace {
// Compile both paths directly into the entry's virtual render method.
template <bool V130>
sead::Color4f pointColor(const sead::Color4f& color) {
    const sead::Color4f fade(0.f, 0.f, 0.f, 0.25f);
    if constexpr (V130)
        return compat::v130::subtract(color, fade);
    else
        return color - fade;
}

template <bool V130, class... Args>
void drawAxis(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawAxis(renderer, args...);
    else
        renderer->drawAxis(args...);
}

template <bool V130, class... Args>
void drawCircle32(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawCircle32(renderer, args...);
    else
        renderer->drawCircle32(args...);
}

template <bool V130, class... Args>
void drawCube(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawCube(renderer, args...);
    else
        renderer->drawCube(args...);
}

template <bool V130, class... Args>
void drawCylinder32(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawCylinder32(renderer, args...);
    else
        renderer->drawCylinder32(args...);
}

template <bool V130, class... Args>
void drawLine(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawLine(renderer, args...);
    else
        renderer->drawLine(args...);
}

template <bool V130, class... Args>
void drawSphere4x8(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawSphere4x8(renderer, args...);
    else
        renderer->drawSphere4x8(args...);
}

template <bool V130, class... Args>
void drawSphere8x16(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawSphere8x16(renderer, args...);
    else
        renderer->drawSphere8x16(args...);
}

template <bool V130, class... Args>
void drawWireCube(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::drawWireCube(renderer, args...);
    else
        renderer->drawWireCube(args...);
}

template <bool V130, class... Args>
void setModelMatrix(sead::PrimitiveRenderer* renderer, const Args&... args) {
    if constexpr (V130)
        compat::v130::setModelMatrix(renderer, args...);
    else
        renderer->setModelMatrix(args...);
}

}  // namespace

void PrimitiveTypePoint::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypePoint::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypePoint::draw(sead::PrimitiveRenderer* renderer) {
    drawSphere4x8<V130>(renderer, mTranslation, mSize, mColor);
}

void PrimitiveTypeLine::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeLine::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeLine::draw(sead::PrimitiveRenderer* renderer) {
    drawLine<V130>(renderer, mPoints[0], mPoints[1], mColor);

    if (mPointsSize[0] > 0.f)
        drawSphere4x8<V130>(renderer, mPoints[0], mPointsSize[0], pointColor<V130>(mColor));
    if (mPointsSize[1] > 0.f)
        drawSphere4x8<V130>(renderer, mPoints[1], mPointsSize[1], pointColor<V130>(mColor));
}

void PrimitiveTypeAxis::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeAxis::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeAxis::draw(sead::PrimitiveRenderer* renderer) {
    drawAxis<V130>(renderer, mTranslation, mSize);
}

void PrimitiveTypeBox::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeBox::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeBox::draw(sead::PrimitiveRenderer* renderer) {

    sead::Matrix34f mtx = sead::Matrix34f::ident;
    mtx.setTranslation(mPos);

    setModelMatrix<V130>(renderer, mtx);

    sead::PrimitiveDrawer::CubeArg shapeAreaSolid(sead::Vector3f::zero, mSize, mFillColor);
    sead::PrimitiveDrawer::CubeArg shapeAreaWire(sead::Vector3f::zero, mSize, mFrameColor);
    drawCube<V130>(renderer, shapeAreaSolid);
    drawWireCube<V130>(renderer, shapeAreaWire);

    setModelMatrix<V130>(renderer, sead::Matrix34f::ident);
}

void PrimitiveTypeArea::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeArea::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeArea::draw(sead::PrimitiveRenderer* renderer) {
    al::Scene* scene = tryGetScene();

    al::AreaObjGroup* group = scene->mLiveActorKit->mAreaObjDirector->getAreaObjGroup(mGroupName);
    if (!group)
        return;

    sead::Color4f cyl = mFrameColor;
    cyl.a *= 0.11f;

    for (int i = 0; i < group->mCount; i++) {
        al::AreaObj* area = group->mBuffer[i];
        const char* shapeType;
        al::tryGetAreaObjStringArg(&shapeType, area, "ModelName");

        sead::Vector3f scale = area->mAreaShape->mScale;
        sead::Vector3f pos;
        pos.x = area->mAreaTR.m[0][3];
        pos.y = area->mAreaTR.m[1][3];
        pos.z = area->mAreaTR.m[2][3];
        setModelMatrix<V130>(renderer, area->mAreaTR);

        if (al::isEqualString(shapeType, "AreaCubeBase")) {  // origin is at the bottom
            sead::PrimitiveDrawer::CubeArg shapeAreaSolid(sead::Vector3f(0, (scale.y / 2 * 1000), 0), scale * 1000.0f, mFillColor);
            sead::PrimitiveDrawer::CubeArg shapeAreaWire(sead::Vector3f(0, (scale.y / 2 * 1000), 0), scale * 1000.0f, mFrameColor);
            drawCube<V130>(renderer, shapeAreaSolid);
            drawWireCube<V130>(renderer, shapeAreaWire);
        }

        if (al::isEqualString(shapeType, "AreaCubeCenter")) {
            sead::PrimitiveDrawer::CubeArg shapeAreaSolid(sead::Vector3f(0, 0, 0), scale * 1000.0f, mFillColor);
            sead::PrimitiveDrawer::CubeArg shapeAreaWire(sead::Vector3f(0, 0, 0), scale * 1000.0f, mFrameColor);
            drawCube<V130>(renderer, shapeAreaSolid);
            drawWireCube<V130>(renderer, shapeAreaWire);
        }

        if (al::isEqualString(shapeType, "AreaCubeTop")) {
            sead::PrimitiveDrawer::CubeArg shapeAreaSolid(sead::Vector3f(0, -(scale.y / 2 * 1000), 0), scale * 1000.0f, mFillColor);
            sead::PrimitiveDrawer::CubeArg shapeAreaWire(sead::Vector3f(0, -(scale.y / 2 * 1000), 0), scale * 1000.0f, mFrameColor);
            drawCube<V130>(renderer, shapeAreaSolid);
            drawWireCube<V130>(renderer, shapeAreaWire);
        }

        if (al::isEqualString(shapeType, "AreaSphere"))
            drawSphere8x16<V130>(renderer, sead::Vector3f(0, 0, 0), scale.x * 1000, cyl);

        if (al::isEqualString(shapeType, "AreaCylinder"))  // origin is at the bottom
            drawCylinder32<V130>(renderer, sead::Vector3f(0, (scale.y / 2 * 1000), 0), scale.x * 1000, scale.y * 1000, cyl);

        if (al::isEqualString(shapeType, "AreaCylinderCenter"))
            drawCylinder32<V130>(renderer, sead::Vector3f(0, 0, 0), scale.x * 1000, scale.y * 1000, cyl);

        if (al::isEqualString(shapeType, "AreaCylinderTop"))
            drawCylinder32<V130>(renderer, sead::Vector3f(0, -(scale.y / 2 * 1000), 0), scale.x * 1000, scale.y * 1000, cyl);
    }

    setModelMatrix<V130>(renderer, sead::Matrix34f::ident);
}

void PrimitiveTypeTriangle::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeTriangle::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeTriangle::draw(sead::PrimitiveRenderer* renderer) {

    drawLine<V130>(renderer, mTriangle.mPositions[0], mTriangle.mPositions[1], mColor);
    drawLine<V130>(renderer, mTriangle.mPositions[1], mTriangle.mPositions[2], mColor);
    drawLine<V130>(renderer, mTriangle.mPositions[2], mTriangle.mPositions[0], mColor);

    drawSphere4x8<V130>(renderer, mTriangle.mPositions[0], 9.f, mColor);
    drawSphere4x8<V130>(renderer, mTriangle.mPositions[1], 9.f, mColor);
    drawSphere4x8<V130>(renderer, mTriangle.mPositions[2], 9.f, mColor);
}

void PrimitiveTypeHitSensor::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeHitSensor::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeHitSensor::draw(sead::PrimitiveRenderer* renderer) {

    if (!mSensor)
        return;
    if (!al::isSensorValid(mSensor))
        return;

    const sead::Vector3f& trans = al::getSensorPos(mSensor);
    float radius = al::getSensorRadius(mSensor);

    if (al::isEqualSubString(mSensor->getName(), "Attack")) {
        // Cyan / Light BLue
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.f, 0.5f, 0.5f, mOpacity});
        return;
    }

    if ((al::isSensorEye(mSensor) || al::isSensorPlayerEye(mSensor))) {
        // Blue
        drawCircle32<V130>(renderer, trans, radius, sead::Color4f{0.f, 0.f, 1.f, mOpacity * 0.85f});
        return;
    }

    if (al::isEqualSubString(mSensor->getName(), "Trample")) {
        // Deep Purple
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.3f, 0.f, 0.75f, mOpacity * 0.5f});
        return;
    }

    if (al::isSensorNpc(mSensor)) {
        // Green
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.f, 1.f, 0.f, mOpacity * 0.75f});
        return;
    }

    if (al::isSensorBindableAll(mSensor)) {
        // Yellow
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.5f, 0.5f, 0.f, mOpacity});
        return;
    }

    if (al::isSensorEnemyBody(mSensor)) {
        // Orange
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.9761f, 0.3014f, 0.012f, mOpacity});
        return;
    }

    if (al::isSensorMapObj(mSensor)) {
        // Pink
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.8f, 0.05f, 0.5f, mOpacity});
        return;
    }

    if (al::isSensorPlayerAll(mSensor)) {
        // Red
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{1.f, 0.f, 0.f, mOpacity * 0.3f});
        return;
    }

    if (al::isSensorHoldObj(mSensor)) {
        // Minty green
        drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.05f, 0.75f, 0.5f, mOpacity});
        return;
    }

    // White
    drawSphere4x8<V130>(renderer, trans, radius, sead::Color4f{0.85f, 0.85f, 0.85f, mOpacity});
}

void PrimitiveTypeHitSensorKeeper::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeHitSensorKeeper::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeHitSensorKeeper::draw(sead::PrimitiveRenderer* renderer) {

    if (!mSensorKeep)
        return;

    for (int i = 0; i < mSensorKeep->mSensorCount; i++) {
        al::HitSensor* curSensor = mSensorKeep->mSensors[i];
        if (!curSensor)
            continue;
        if (!al::isSensorValid(curSensor))
            continue;

        sead::Vector3f sensorTrans = al::getSensorPos(curSensor);
        float sensorRadius = al::getSensorRadius(curSensor);
        const char* sensorName = curSensor->mName;

        if (mSensorTypes & HitSensorType_ATTACK && al::isEqualSubString(sensorName, "Attack")) {
            mColor = {0.f, 0.5f, 0.5f, mOpacity};  // Cyan / Light BLue
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_EYE && (al::isSensorEye(curSensor) || al::isSensorPlayerEye(curSensor))) {
            mColor = {0.f, 0.f, 1.f, mOpacity * 0.85f};  // Blue
            drawCircle32<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_TRAMPLE && al::isEqualSubString("Trample", sensorName)) {
            mColor = {0.3f, 0.f, 0.75f, mOpacity * 0.5f};  // Deep Purple
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_NPC && al::isSensorNpc(curSensor)) {
            mColor = {0.f, 1.f, 0.f, mOpacity * 0.75f};  // Green
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_BIND && al::isSensorBindableAll(curSensor)) {
            mColor = {0.5f, 0.5f, 0.f, mOpacity};  // Yellow
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_ENEMYBODY && al::isSensorEnemyBody(curSensor)) {
            mColor = {0.9761f, 0.3014f, 0.012f, mOpacity};  // Orange
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_MAPOBJ && al::isSensorMapObj(curSensor)) {
            mColor = {0.8f, 0.05f, 0.5f, mOpacity};  // Pink
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_PLAYERALL && al::isSensorPlayerAll(curSensor)) {
            mColor = {1.f, 0.f, 0.f, mOpacity * 0.3f};  // Red
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_HOLDOBJ && al::isSensorHoldObj(curSensor)) {
            mColor = {0.05f, 0.75f, 0.5f, mOpacity};  // Minty green
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }

        if (mSensorTypes & HitSensorType_MISC) {
            mColor = {0.85f, 0.85f, 0.85f, mOpacity};  // White
            drawSphere4x8<V130>(renderer, sensorTrans, sensorRadius, mColor);
            continue;
        }
    }
}

void PrimitiveTypeBezierCurve::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeBezierCurve::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeBezierCurve::draw(sead::PrimitiveRenderer* renderer) {
    float percisionRate = 1.f / static_cast<float>(mPercision);
    float rangePoint = 0.f;

    sead::Vector3f startPos;
    sead::Vector3f endPos;

    while (rangePoint <= 1.f) {
        mCurve->calcPos(&startPos, rangePoint);
        rangePoint += percisionRate;
        mCurve->calcPos(&endPos, rangePoint);

        drawLine<V130>(renderer, startPos, endPos, mColor);
    }

    mCurve->calcPos(&startPos, 0.f);
    drawSphere4x8<V130>(renderer, startPos, 15.f, mColor);

    mCurve->calcPos(&endPos, 1.f);
    drawSphere4x8<V130>(renderer, endPos, 15.f, mColor);
}

void PrimitiveTypeRail::render() { draw<false>(sead::PrimitiveRenderer::instance()); }
void PrimitiveTypeRail::render130(sead::PrimitiveRenderer* renderer) { draw<true>(renderer); }

template <bool V130>
void PrimitiveTypeRail::draw(sead::PrimitiveRenderer* renderer) {
    float railLength = mRail->getTotalLength();
    float percisionRate = railLength / static_cast<float>(mPercision);
    float rangePoint = 0.f;

    sead::Vector3f startPos;
    sead::Vector3f endPos;

    while (rangePoint <= railLength) {
        mRail->calcPos(&startPos, rangePoint);
        rangePoint += percisionRate;
        mRail->calcPos(&endPos, rangePoint);

        drawLine<V130>(renderer, startPos, endPos, mColor);
    }

    mRail->calcPos(&startPos, 0.f);
    drawSphere4x8<V130>(renderer, startPos, 20.f, mColor);

    mRail->calcPos(&endPos, railLength);
    drawSphere4x8<V130>(renderer, endPos, 20.f, mColor);
}
