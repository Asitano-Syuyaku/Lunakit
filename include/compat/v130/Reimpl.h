#pragma once
#include "sead/controller/seadControllerDefine.h"
#include "sead/gfx/seadPrimitiveRenderer.h"
#include "sead/prim/seadSafeString.h"

#include "al/Library/Collision/KCollisionServer.h"
#include "al/Library/Nerve/NerveStateCtrl.h"
class PlayerCapActionHistory;
class FukuwaraiWatcher;
class FukuwaraiFaceParts;

namespace al {
class ByamlWriter;
class RailRider;
class IUseCamera;
class FrustumRadar;
class AnimPlayerSkl;
class ExecutorListActorDraw;
class ExecutorListLayoutDrawBase;
class ExecutorListActorModelDrawBase;
class ExecutorListActorExecuteBase;
class ExecutorListLayoutUpdate;
class ExecuteTableHolderDraw;
class ExecuteTableHolderUpdate;
}  // namespace al

namespace sead {
class Controller;
class ControllerAddon;
}  // namespace sead

namespace compat::v130 {
// These dependencies have no high binding in L1-final. Supply only after verification.
using SetWeight = void (*)(al::AnimPlayerSkl*, int, float);
using CalcAnimation = void (*)(al::AnimPlayerSkl*);
using LayoutToWorld = void (*)(sead::Vector3f*, const al::IUseCamera*, const sead::Vector2f&, float);
using DeviceMatrix = const sead::Matrix44f& (*)(const sead::Projection&);
using PartScore = float (*)(const FukuwaraiFaceParts*, bool);
void clearCapJumpAndWallAirLimit(PlayerCapActionHistory* history);
// n0
void clearCapJump(PlayerCapActionHistory* history);
// n1
void addFloat(al::ByamlWriter* writer, const char* key, float f);
// n2
al::NerveStateCtrl::State* findStateInfo(al::NerveStateCtrl* p, const al::Nerve* nerve);
// n3
bool isEqualSubString(const sead::SafeString& text, const sead::SafeString& key);
// n4
sead::Heap* getSceneResourceHeap();
// n5
void setSklAnimBlendWeight(al::LiveActor* actor, float w, int i, SetWeight weight, CalcAnimation calc);
// n6
al::ExecutorListActorDraw* registerExecutorListActor(al::ExecuteTableHolderDraw* holder, al::ExecutorListActorDraw* value);
// n7
al::ExecutorListLayoutDrawBase* registerExecutorListLayout(al::ExecuteTableHolderDraw* holder, al::ExecutorListLayoutDrawBase* value);
// n8
al::ExecutorListActorModelDrawBase* registerExecutorListActorModel(al::ExecuteTableHolderDraw* holder, al::ExecutorListActorModelDrawBase* value);
// n9
void registerExecutorListActor(al::ExecuteTableHolderUpdate* holder, al::ExecutorListActorExecuteBase* value);
// n10
void registerExecutorListLayout(al::ExecuteTableHolderUpdate* holder, al::ExecutorListLayoutUpdate* value);
// n11
void calcWorldPosFromScreenPos(sead::Vector3f* out, const al::IUseCamera* cam, const sead::Vector2f& v, float depth, LayoutToWorld layout);
// n12
float getFar(const al::IUseCamera* cam, int i);
// n13
float powerIn(float x, float e);
// n14
void setMoveGoingEnd(al::RailRider* p);
// n15
void setMoveGoingStart(al::RailRider* p);
// n16
bool tryAllocBuffer(sead::PtrArrayImpl* array, int n, sead::Heap* heap, int align);
// n17
void setDrawContext(sead::PrimitiveDrawer* drawer, sead::DrawContext* ctx);
// n18
void drawCircle32(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, const sead::Color4f& c);
// n19
void drawWireCube(sead::PrimitiveRenderer* renderer, const sead::PrimitiveDrawer::CubeArg& q);
// n20
void drawSphere4x8(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, const sead::Color4f& c);
// n21
void setProjection(sead::PrimitiveRenderer* renderer, const sead::Projection& proj, DeviceMatrix device);
// n22
void drawCylinder32(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, float h, const sead::Color4f& c);
// n23
void drawSphere8x16(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, const sead::Color4f& c);
// n24
void setModelMatrix(sead::PrimitiveRenderer* renderer, const sead::Matrix34f& m);
// n25
void end(sead::PrimitiveRenderer* renderer);
// n26
void begin(sead::PrimitiveRenderer* renderer);
// n27
void drawAxis(sead::PrimitiveRenderer* renderer, const sead::Vector3f& a, float l);
// n28
void drawCube(sead::PrimitiveRenderer* renderer, const sead::PrimitiveDrawer::CubeArg& q);
// n29
void drawLine(sead::PrimitiveRenderer* renderer, const sead::Vector3f& a, const sead::Vector3f& b, const sead::Color4f& c);
// n30
void setCamera(sead::PrimitiveRenderer* renderer, const sead::Camera& cam);
// n31
sead::Color4f subtract(const sead::Color4f& x, const sead::Color4f& y);
// n32
int calcTotalScore(const FukuwaraiWatcher* watcher, PartScore score);
// n33
float calcScoreAngleRate(const FukuwaraiFaceParts* part);
// n34
bool judgeInArea(const al::FrustumRadar* radar, const sead::Vector3f& v, float radius);
// n35
bool judgeInAreaObb(const al::FrustumRadar* radar, const sead::Matrix34f* m, const sead::BoundBox3f& box);
// n36
const al::KCPrismData& getPrismData(const al::KCollisionServer*, unsigned i, const al::KCPrismHeader* h);
// n37
const sead::Vector3f& getVertexData(const al::KCollisionServer*, unsigned i, const al::KCPrismHeader* h);
// n38
int getTriangleNum(const al::KCollisionServer*, const al::KCPrismHeader* h);
// n39
sead::ControllerAddon* getAddonByOrder(const sead::Controller* controller, sead::ControllerDefine::AddonId id, int index);
}  // namespace compat::v130
