#include "compat/v130/Reimpl.h"

#include "compat/v130/GameFunctions.h"
#include "compat/v130/Logic.h"

namespace compat::v130 {
namespace {
using P = game::Bytes;
using V = sead::Vector3f;
using C = sead::Color4f;
using M = sead::Matrix34f;
static_assert(sizeof(M) == 48 && sizeof(V) == 12 && sizeof(al::KCPrismData) == 20);

inline P bytes(const void* p) {
    return reinterpret_cast<P>(const_cast<void*>(p));
}

template <class T = P>
T& at(P p, long k = 0) {
    return *reinterpret_cast<T*>(p + k);
}

}  // namespace

void clearCapJumpAndWallAirLimit(PlayerCapActionHistory* history) {
    game::clearPaired(bytes(history));
}

void clearCapJump(PlayerCapActionHistory* history) {
    // Standalone offset remains low confidence. Use the paired path in SettingsHooks.
    bytes(history)[0x38] = 1;
}

void addFloat(al::ByamlWriter* writer, const char* key, float f) {
    P p = bytes(writer);
    P old = P(1);
    if (P heap = at(p, 8))
        old = game::switchHeap(game::heapMgr(), heap);
    game::virtualCall<11>(at<P*>(p, 64)[at<int>(p, 76)], key, f);
    if (old != P(1))
        game::switchHeap(game::heapMgr(), old);
}

al::NerveStateCtrl::State* findStateInfo(al::NerveStateCtrl* p, const al::Nerve* nerve) {
    for (int i = 0; i < p->mStateCount; ++i)
        if (p->mStates[i].nerve == nerve)
            return &p->mStates[i];
    return nullptr;
}

bool isEqualSubString(const sead::SafeString& text, const sead::SafeString& key) {
    P p = bytes(&text), q = bytes(&key);
    game::virtualCall<3>(p);
    auto a = at<const char*>(p, 8);
    game::virtualCall<3>(q);
    return detail::contains(a, at<const char*>(q, 8));
}

sead::Heap* getSceneResourceHeap() {
    return at<sead::Heap*>(at(game::scene()), 16);
}

void setSklAnimBlendWeight(al::LiveActor* actor, float w, int i, SetWeight weight, CalcAnimation calc) {
    auto skl = [=] { return at<al::AnimPlayerSkl*>(at(bytes(actor), 0x88), 32); };
    weight(skl(), i, w);
    calc(skl());
}

al::ExecutorListActorDraw* registerExecutorListActor(al::ExecuteTableHolderDraw* holder, al::ExecutorListActorDraw* value) {
    P p = bytes(holder);
    return detail::append(at<al::ExecutorListActorDraw**>(p, 56), at<int>(p, 52), value);
}

al::ExecutorListLayoutDrawBase* registerExecutorListLayout(al::ExecuteTableHolderDraw* holder, al::ExecutorListLayoutDrawBase* value) {
    P p = bytes(holder);
    return detail::append(at<al::ExecutorListLayoutDrawBase**>(p, 88), at<int>(p, 84), value);
}

al::ExecutorListActorModelDrawBase* registerExecutorListActorModel(al::ExecuteTableHolderDraw* holder, al::ExecutorListActorModelDrawBase* value) {
    P p = bytes(holder);
    return detail::append(at<al::ExecutorListActorModelDrawBase**>(p, 72), at<int>(p, 68), value);
}

void registerExecutorListActor(al::ExecuteTableHolderUpdate* holder, al::ExecutorListActorExecuteBase* value) {
    P p = bytes(holder);
    detail::append(at<al::ExecutorListActorExecuteBase**>(p, 56), at<int>(p, 52), value);
}

void registerExecutorListLayout(al::ExecuteTableHolderUpdate* holder, al::ExecutorListLayoutUpdate* value) {
    P p = bytes(holder);
    detail::append(at<al::ExecutorListLayoutUpdate**>(p, 72), at<int>(p, 68), value);
}

void calcWorldPosFromScreenPos(sead::Vector3f* out, const al::IUseCamera* cam, const sead::Vector2f& v, float depth, LayoutToWorld layout) {
    layout(out, cam, {v.x - 640, -(v.y - 360)}, depth);
}

float getFar(const al::IUseCamera* cam, int i) {
    return game::farPlane(at<P*>(at(game::virtualCall<0, P>(bytes(cam)), 16), 8)[i]);
}

float powerIn(float x, float e) {
    return game::power(x, e);
}

void setMoveGoingEnd(al::RailRider* p) {
    bytes(p)[40] = 1;
}

void setMoveGoingStart(al::RailRider* p) {
    bytes(p)[40] = 0;
}

bool tryAllocBuffer(sead::PtrArrayImpl* array, int n, sead::Heap* heap, int align) {
    P p = bytes(array);
    if (n < 1)
        return false;
    P q = game::allocate(int(unsigned(n) * 8), bytes(heap), align);
    if (!q)
        return false;
    at(p, 8) = q;
    at<int>(p) = 0;
    at<int>(p, 4) = n;
    return true;
}

void setDrawContext(sead::PrimitiveDrawer* drawer, sead::DrawContext* ctx) {
    at<sead::DrawContext*>(bytes(drawer), 32) = ctx;
}

template <int slot>
static inline __attribute__((always_inline)) void shape(P r, V c, V size, const C* a, const C* b) {
    M m = *at<M*>(r, 48);
    for (auto& row : m.m) {
        row[3] += row[0] * c.x + row[1] * c.y + row[2] * c.z;
        row[0] *= size.x;
        row[1] *= size.y;
        row[2] *= size.z;
    }
    if constexpr (slot == 15)
        game::virtualCall<15>(game::drawMgr(), at(r, 72), &m, a);
    else
        game::virtualCall<slot>(game::drawMgr(), at(r, 72), &m, a, b);
}

void drawCircle32(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, const sead::Color4f& c) {
    P r = bytes(renderer);
    shape<15>(r, v, {2 * f, 2 * f, 2 * f}, &c, &c);
}

void drawWireCube(sead::PrimitiveRenderer* renderer, const sead::PrimitiveDrawer::CubeArg& q) {
    P r = bytes(renderer);
    shape<8>(r, q.mCenter, q.mSize, &q.mColor0, &q.mColor1);
}

void drawSphere4x8(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, const sead::Color4f& c) {
    P r = bytes(renderer);
    shape<10>(r, v, {2 * f, 2 * f, 2 * f}, &c, &c);
}

void setProjection(sead::PrimitiveRenderer* renderer, const sead::Projection& proj, DeviceMatrix device) {
    P r = bytes(renderer);
    __builtin_memcpy(r + 128, &device(proj), 64);
    at(r, 64) = r + 128;
}

void drawCylinder32(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, float h, const sead::Color4f& c) {
    P r = bytes(renderer);
    shape<17>(r, v, {2 * f, h, 2 * f}, &c, &c);
}

void drawSphere8x16(sead::PrimitiveRenderer* renderer, const sead::Vector3f& v, float f, const sead::Color4f& c) {
    P r = bytes(renderer);
    shape<11>(r, v, {2 * f, 2 * f, 2 * f}, &c, &c);
}

void setModelMatrix(sead::PrimitiveRenderer* renderer, const sead::Matrix34f& m) {
    P r = bytes(renderer);
    __builtin_memcpy(r + 192, &m, 48);
    at(r, 48) = r + 192;
}

void end(sead::PrimitiveRenderer* renderer) {
    P r = bytes(renderer);
    game::virtualCall<3>(game::drawMgr(), at(r, 72));
}

void begin(sead::PrimitiveRenderer* renderer) {
    P r = bytes(renderer);
    game::virtualCall<2>(game::drawMgr(), at(r, 72), at(r, 56), at(r, 64));
}

void drawAxis(sead::PrimitiveRenderer* renderer, const sead::Vector3f& a, float l) {
    const C rgb[] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
    V x{a.x + l, a.y, a.z}, y{a.x, a.y + l, a.z}, z{a.x, a.y, a.z + l};
    drawLine(renderer, a, x, rgb[0]);
    drawLine(renderer, a, y, rgb[1]);
    drawLine(renderer, a, z, rgb[2]);
}

void drawCube(sead::PrimitiveRenderer* renderer, const sead::PrimitiveDrawer::CubeArg& q) {
    P r = bytes(renderer);
    shape<7>(r, q.mCenter, q.mSize, &q.mColor0, &q.mColor1);
}

void drawLine(sead::PrimitiveRenderer* renderer, const sead::Vector3f& a, const sead::Vector3f& b, const sead::Color4f& c) {
    P r = bytes(renderer);
    V d{b.x - a.x, b.y - a.y, b.z - a.z};
    float l = __builtin_sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    float inv = l > 0 ? 1 / l : 1;
    float t = 1 + d.x * inv, y = 0, z = 0, w = 1;
    if (t > 0x1p-23f) {
        float k = __builtin_sqrtf(2 * t);
        w = k * .5f;
        y = -d.z * inv / k;
        z = d.y * inv / k;
    }
    M local;
    float rows[3][4] = {{(1 - 2 * y * y - 2 * z * z) * l, -2 * w * z, 2 * w * y, a.x + d.x * .5f},
                        {2 * w * z * l, 1 - 2 * z * z, 2 * y * z, a.y + d.y * .5f},
                        {-2 * w * y * l, 2 * y * z, 1 - 2 * y * y, a.z + d.z * .5f}};
    __builtin_memcpy(&local, rows, sizeof(rows));
    M result;
    for (int i = 0; i < 3; i++) {
        auto row = at<M*>(r, 48)->m[i];
        for (int j = 0; j < 4; j++)
            result.m[i][j] = row[0] * local.m[0][j] + row[1] * local.m[1][j] + row[2] * local.m[2][j];
        result.m[i][3] += row[3];
    }
    game::virtualCall<9>(game::drawMgr(), at(r, 72), &result, &c, &c);
}

void setCamera(sead::PrimitiveRenderer* renderer, const sead::Camera& cam) {
    P r = bytes(renderer);
    __builtin_memcpy(r + 80, bytes(&cam) + 8, 48);
    at(r, 56) = r + 80;
}

sead::Color4f subtract(const sead::Color4f& x, const sead::Color4f& y) {
    return {x.r - y.r, x.g - y.g, x.b - y.b, x.a - y.a};
}

int calcTotalScore(const FukuwaraiWatcher* watcher, PartScore score) {
    P p = bytes(watcher);
    float sum = 0;
    int count = at<int>(at(p, 264), 20);
    for (int i = 0; i < count; i++)
        sum += score(at<const FukuwaraiFaceParts**>(at(p, 264), 24)[i], p[560]);
    return detail::roundedScore(sum);
}

float calcScoreAngleRate(const FukuwaraiFaceParts* part) {
    P p = bytes(part);
    float delta = at<float>(game::rotation(p), 4) - at<float>(p, 280);
    return detail::angleRate(delta, game::equal("FukuwaraiMarioNose", game::model(p)));
}

bool judgeInArea(const al::FrustumRadar* radar, const sead::Vector3f& v, float radius) {
    P p = bytes(radar);
    return game::area(p, bytes(&v), radius, at<float>(p, 84), at<float>(p, 88));
}

bool judgeInAreaObb(const al::FrustumRadar* radar, const sead::Matrix34f* m, const sead::BoundBox3f& box) {
    P p = bytes(radar);
    return game::obb(p, bytes(m), bytes(&box), at<float>(p, 84), at<float>(p, 88));
}

const al::KCPrismData& getPrismData(const al::KCollisionServer*, unsigned i, const al::KCPrismHeader* h) {
    return reinterpret_cast<const al::KCPrismData*>(bytes(h) + h->trianglesOffset)[int(i)];
}

const sead::Vector3f& getVertexData(const al::KCollisionServer*, unsigned i, const al::KCPrismHeader* h) {
    return reinterpret_cast<const sead::Vector3f*>(bytes(h) + h->positionsOffset)[int(i)];
}

int getTriangleNum(const al::KCollisionServer*, const al::KCPrismHeader* h) {
    return (static_cast<unsigned long>(h->octreeOffset) - h->trianglesOffset) / sizeof(al::KCPrismData);
}

sead::ControllerAddon* getAddonByOrder(const sead::Controller* controller, sead::ControllerDefine::AddonId id, int index) {
    P p = bytes(controller);
    unsigned order = index;
    for (P node = at(p, 336); node != p + 328; node = at(node, 8)) {
        P q = node - at<int>(p, 348);
        if (at<int>(q, 24) == id && order-- == 0)
            return reinterpret_cast<sead::ControllerAddon*>(q);
    }
    return nullptr;
}
}  // namespace compat::v130
