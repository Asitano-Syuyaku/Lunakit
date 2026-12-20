// KFRCascade5 collider trace for SMO 1.3.0 (diagnostic only).
//
// Records PlayerCollider / CollisionMultiShape / GroundMoveControl values at
// function entry and exit into a static buffer for a TAS frame window. Nothing
// is written to game memory. The buffer is read after the run with yuzu MCP
// mem_read; find it with the magic "LKKFRTR1" (symbol gKfrTrace in the .nss).
//
// Offsets are SMO 1.3.0 main offsets matched against 1.0.0 (OdysseyDecomp
// names). Member offsets were confirmed on 1.3.0 instructions. Every hook
// checks the original first instruction and installs nothing on a mismatch.

#include "smo-tas/KfrTrace130.h"

#include <cstdio>
#include <cstring>

#include "hk/hook/Trampoline.h"
#include "hk/ro/RoUtil.h"
#include "hk/types.h"

#include "nn/fs.h"

#include "smo-tas/STAS.h"

namespace {

struct V3 {
    f32 x, y, z;
};

struct Rec {
    u32 frame;
    u16 kind;
    u16 depth;
    u32 seq;
    u32 pad;
    u64 obj;
    u32 w[26];
};
static_assert(sizeof(Rec) == 128);

constexpr u32 cCap = 8192;

struct Trace {
    char magic[8];
    u32 version, recSize;
    u32 count, cap;
    s32 lo, hi;
    u32 enable, dropped, seq, installed;
    u32 dumpReq, dumpCount, dumpResult, kindMask;  // kindMask: bit k = record kind k (0 = all)
    Rec recs[cCap];
};
static_assert(offsetof(Trace, recs) == 0x40);

enum Kind : u16 {
    UcIn = 1,
    UcOut,
    ColIn,
    ColOut,
    FcpIn,
    FcpOut,
    ArrowOut,
    CbIn,
    CbOut,
    CrvaIn,
    CrvaOut,
    Legs,
    UnsIn,
    UnsOut,
    Cibc,
    OnGround,
    Frame,
    MoveInput,
    SlopeIn,
    MoveDir,
};

}  // namespace

extern "C" {
Trace gKfrTrace __attribute__((used)) = {};
}

namespace {

int sInCollide = 0;  // > 0 while PlayerCollider::collide runs (filters other users)

s32 curFrame() {
    auto* stas = STAS::instance();
    return stas ? static_cast<s32>(stas->getCurFrame()) : -1;
}

Rec* rec(Kind kind, const void* obj) {
    auto& t = gKfrTrace;
    if (!t.enable)
        return nullptr;
    const s32 f = curFrame();
    if (f < t.lo || f > t.hi)
        return nullptr;
    if (t.kindMask && !(t.kindMask & (1u << kind)))
        return nullptr;
    if (t.count >= t.cap) {
        t.dropped++;
        return nullptr;
    }
    Rec* r = &t.recs[t.count++];
    std::memset(r, 0, sizeof(Rec));
    r->frame = static_cast<u32>(f);
    r->kind = kind;
    r->depth = static_cast<u16>(sInCollide);
    r->seq = t.seq++;
    r->obj = reinterpret_cast<u64>(obj);
    return r;
}

template <typename T>
T rd(const void* base, uintptr_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const u8*>(base) + off, sizeof(T));
    return v;
}

// copy n 32-bit words from base+off into r->w[at..]
void cp(Rec* r, int at, const void* base, uintptr_t off, int n) {
    if (base)
        std::memcpy(&r->w[at], reinterpret_cast<const u8*>(base) + off, n * 4);
}

void putV(Rec* r, int at, const V3& v) {
    std::memcpy(&r->w[at], &v, 12);
}

// Common PlayerCollider (C) state: 0x28 pos, 0x34 size, 0x70 ground depth,
// 0xbc ground frames, 0x108 flags, 0x198 avg pos, 0x1a4 ground normal.
void putState(Rec* r, int at, const void* c) {
    cp(r, at + 0, c, 0x28, 4);   // prev pos xyz, size
    cp(r, at + 4, c, 0x70, 1);   // ground depth
    cp(r, at + 5, c, 0xbc, 1);   // ground frames
    cp(r, at + 6, c, 0x108, 1);  // result flags
    cp(r, at + 7, c, 0x198, 3);  // ground avg pos
    cp(r, at + 10, c, 0x1a4, 3); // ground normal
}

// Leg arrays of C: 0x168 PtrArray<HitInfo>, 0x178 f32 max depth, 0x188 margin.
void putLegs(const void* c) {
    Rec* r = rec(Legs, c);
    if (!r)
        return;
    const s32 n = rd<s32>(c, 0x168);
    const auto hits = rd<const void* const*>(c, 0x170);
    const auto depth = rd<const f32*>(c, 0x180);
    r->w[0] = static_cast<u32>(n);
    for (int i = 0; i < 3 && i < n; i++) {
        const void* h = hits ? hits[i] : nullptr;
        const int at = 1 + i * 8;
        if (depth)
            std::memcpy(&r->w[at], &depth[i], 4);
        if (h) {
            cp(r, at + 1, h, 0x18, 3);  // face normal
            cp(r, at + 4, h, 0x70, 1);  // depth
            cp(r, at + 5, h, 0x74, 3);  // hit pos (world)
        }
    }
    if (n > 0 && hits)
        r->pad = static_cast<u32>(reinterpret_cast<u64>(hits[0]));
}

// PlayerColliderHakoniwa::updateCollider(const sead::Vector3f&)
const void* viewMtx(const void* actor);
extern const void* sViewMtx;
extern const void* sPlayer;

HkTrampoline sUpdateCollider = [](TrampolineStatic(), void* self, const V3* move) -> V3 {
    if (gKfrTrace.enable && !sViewMtx && sPlayer)
        sViewMtx = viewMtx(sPlayer);
    const void* c = rd<const void*>(self, 0x30);
    if (Rec* r = rec(UcIn, self)) {
        putV(r, 0, *move);
        if (c) {
            const void* pos = rd<const void*>(c, 0x18);
            const void* mtx = rd<const void*>(c, 0x10);
            cp(r, 3, pos, 0, 3);
            cp(r, 6, mtx, 0, 12);
            putState(r, 13, c);
        }
    }
    const V3 out = orig(self, move);
    if (Rec* r = rec(UcOut, self)) {
        putV(r, 0, out);
        if (c) {
            putState(r, 3, c);
        }
    }
    return out;
};

// PlayerCollider::collide(const sead::Vector3f&)
HkTrampoline sCollide = [](TrampolineStatic(), void* c, const V3* move) -> V3 {
    if (Rec* r = rec(ColIn, c)) {
        putV(r, 0, *move);
        cp(r, 3, rd<const void*>(c, 0x18), 0, 3);  // start pos
        cp(r, 6, c, 0x38, 12);                      // prev pose Matrix34
        const void* keeper = rd<const void*>(c, 0xf0);
        cp(r, 18, keeper, 0xc, 1);                  // keeper bounding radius
        cp(r, 19, c, 0xf8, 1);                      // shape scale
        cp(r, 20, c, 0x10c, 1);                     // fast-move / recovery flags (u16 x2)
        cp(r, 21, c, 0x34, 1);                      // prev size
        cp(r, 22, c, 0xbc, 1);
        cp(r, 23, c, 0x70, 1);
    }
    sInCollide++;
    const V3 out = orig(c, move);
    sInCollide--;
    if (Rec* r = rec(ColOut, c)) {
        putV(r, 0, out);
        putState(r, 3, c);
        cp(r, 16, rd<const void*>(c, 0x10), 0, 12);  // current pose Matrix34
    }
    if (gKfrTrace.enable)
        putLegs(c);
    return out;
};

// PlayerCollider::findCollidePos(al::SpherePoseInterpolator*)
HkTrampoline sFindCollidePos = [](TrampolineStatic(), void* c, void* interp) -> bool {
    if (Rec* r = rec(FcpIn, c)) {
        cp(r, 0, interp, 0x0, 19);   // pos, move, radius x2, quat x2, step
        cp(r, 19, interp, 0x44, 2);  // curr, prev
    }
    const bool hit = orig(c, interp);
    if (Rec* r = rec(FcpOut, c)) {
        r->w[0] = hit;
        cp(r, 1, interp, 0x40, 3);  // step, curr, prev
        cp(r, 4, c, 0xc0, 12);      // sweep pose Matrix34
        cp(r, 16, c, 0x108, 1);
    }
    return hit;
};

// CollisionShapeInfoArrow::calcWorldShapeInfo(const sead::Matrix34f&, float)
HkTrampoline sArrowWorld = [](TrampolineStatic(), void* a, const void* mtx, f32 scale) -> void {
    orig(a, mtx, scale);
    if (!sInCollide)
        return;
    if (Rec* r = rec(ArrowOut, a)) {
        cp(r, 0, a, 0x18, 1);  // leg index
        std::memcpy(&r->w[1], &scale, 4);
        cp(r, 2, a, 0x64, 9);  // world start, end, vec
        cp(r, 11, a, 0x54, 1); // margin
        cp(r, 12, mtx, 0, 12);
        const char* name = rd<const char*>(a, 0x10);
        if (name)
            std::strncpy(reinterpret_cast<char*>(&r->w[24]), name, 8);
    }
};

// Snapshot of CollisionShapeKeeper result counts (0x20 regular, 0x38 support).
void putCounts(Rec* r, int at, const void* ms) {
    const void* keeper = rd<const void*>(ms, 0x18);
    cp(r, at, keeper, 0x20, 1);
    cp(r, at + 1, keeper, 0x38, 1);
    cp(r, at + 2, ms, 0x38, 1);  // current shape index
}

// CollisionMultiShape::callbackFromServer(const al::KCPrismData*, const al::KCPrismHeader*)
HkTrampoline sCallback =
    [](TrampolineStatic(), void* ms, const void* prism, const void* header) -> void {
    Rec* in = sInCollide ? rec(CbIn, ms) : nullptr;
    if (in) {
        cp(in, 0, prism, 0, 5);  // raw KCPrismData (0x14)
        const u64 hp = reinterpret_cast<u64>(header);
        const u64 pp = reinterpret_cast<u64>(prism);
        in->w[5] = static_cast<u32>(hp);
        in->w[6] = static_cast<u32>(hp >> 32);
        in->w[7] = static_cast<u32>(pp);
        in->w[8] = static_cast<u32>(pp >> 32);
        cp(in, 9, header, 0, 8);  // raw header words (offsets)
        putCounts(in, 17, ms);
        cp(in, 20, ms, 0x3c, 1);  // scale
    }
    orig(ms, prism, header);
    if (in) {
        if (Rec* r = rec(CbOut, ms)) {
            putCounts(r, 0, ms);
            // shape pointer of the current index (matches ArrowOut obj for the legs)
            const void* keeper = rd<const void*>(ms, 0x18);
            const s32 idx = rd<s32>(ms, 0x38);
            if (keeper && idx >= 0 && idx < rd<s32>(keeper, 0x10)) {
                const u64 sp = reinterpret_cast<u64>(rd<const void* const*>(keeper, 0x18)[idx]);
                r->w[3] = static_cast<u32>(sp);
                r->w[4] = static_cast<u32>(sp >> 32);
            }
            // newly registered result: regular (count +0x20, array +0x30) or support (+0x38, +0x48)
            const s32 reg0 = static_cast<s32>(in->w[17]), sup0 = static_cast<s32>(in->w[18]);
            const s32 reg1 = static_cast<s32>(r->w[0]), sup1 = static_cast<s32>(r->w[1]);
            const void* res = nullptr;
            if (keeper && reg1 > reg0) {
                res = rd<const void* const*>(keeper, 0x30)[reg1 - 1];
                r->w[5] = 1;
            } else if (keeper && sup1 > sup0) {
                res = rd<const void* const*>(keeper, 0x48)[sup1 - 1];
                r->w[5] = 2;
            }
            if (res) {
                cp(r, 6, res, 0x0, 9);    // +0x00..0x24 (triangle: parts, prism, header, face normal)
                cp(r, 15, res, 0x70, 4);  // depth, hit pos
            }
        }
    }
};

// PlayerCollider::calcResultVecArrow(BitFlag*, Vector3f* x4, const CollidedShapeResult*)
using CrvaFn = void (*)(void*, void*, void*, void*, void*, void*, const void*, void*);
HkTrampoline sCrva = [](TrampolineStatic(), void* c, void* flag, void* a, void* b, void* d, void* e,
                                const void* res, void* x7) -> void {
    if (Rec* r = rec(CrvaIn, c)) {
        putState(r, 0, c);
        cp(r, 13, a, 0, 3);
        cp(r, 16, b, 0, 3);
        cp(r, 19, d, 0, 3);
        cp(r, 22, e, 0, 3);
    }
    orig(c, flag, a, b, d, e, res, x7);
    if (Rec* r = rec(CrvaOut, c)) {
        putState(r, 0, c);
        cp(r, 13, a, 0, 3);
        cp(r, 16, b, 0, 3);
        cp(r, 19, d, 0, 3);
        cp(r, 22, e, 0, 3);
    }
    putLegs(c);
};

// PlayerActionGroundMoveControl::updateNormalAndSnap(sead::Vector3f*)
HkTrampoline sUpdateNormalAndSnap = [](TrampolineStatic(), void* g, V3* vel) -> void {
    if (Rec* r = rec(UnsIn, g)) {
        putV(r, 0, *vel);
        cp(r, 3, g, 0x2c, 3);
        cp(r, 6, g, 0xc8, 3);
        cp(r, 9, g, 0xc4, 1);
    }
    orig(g, vel);
    if (Rec* r = rec(UnsOut, g)) {
        putV(r, 0, *vel);
        cp(r, 3, g, 0x2c, 3);
        cp(r, 6, g, 0xc8, 3);
        cp(r, 9, g, 0xc4, 1);
    }
};

// PlayerActionGroundMoveControl::calcInitBrakeOnCounter()
HkTrampoline sCibc = [](TrampolineStatic(), void* g) -> void {
    if (Rec* r = rec(Cibc, g))
        cp(r, 0, g, 0x2c, 3);
    orig(g);
    if (Rec* r = rec(Cibc, g)) {
        r->w[25] = 1;
        cp(r, 0, g, 0x2c, 3);
    }
};

// rs::isOnGround(const al::LiveActor*, const IUsePlayerCollision*)
HkTrampoline sIsOnGround = [](TrampolineStatic(), const void* actor, const void* col) -> bool {
    const bool on = orig(actor, col);
    if (Rec* r = rec(OnGround, actor)) {
        r->w[0] = on;
        const u64 p = reinterpret_cast<u64>(col);
        r->w[1] = static_cast<u32>(p);
        r->w[2] = static_cast<u32>(p >> 32);
    }
    return on;
};


// PlayerInput::calcMoveInputImpl(sead::Vector3f*, const sead::Vector3f& up, bool, bool, bool) const
// Records the returned world direction and, from the same actor, the matrix
// PlayerFunction::getPlayerViewMtx returns (a virtual getter at 1.3.0 0x3ea500).
using ViewMtxFn = const void* (*)(const void*);
const void* sViewMtx = nullptr;  // defined here, declared above  // matrix pointer returned by the last getPlayerViewMtx call (copied per frame)

const void* viewMtx(const void* actor) {
    if (!actor)
        return nullptr;
    const auto fn = reinterpret_cast<ViewMtxFn>(hk::ro::getMainModule()->text().start() + 0x3ea500);
    return fn(actor);
}

HkTrampoline sMoveInput = [](TrampolineStatic(), const void* input, V3* out, const V3* up, bool a, bool b, bool c) -> void {
    orig(input, out, up, a, b, c);
    if (gKfrTrace.enable && !sViewMtx)
        sViewMtx = viewMtx(rd<const void*>(input, 0x0));
    if (Rec* r = rec(MoveInput, input)) {
        putV(r, 0, *out);
        putV(r, 3, *up);
        r->w[6] = a | (b << 8) | (c << 16);
        const void* actor = rd<const void*>(input, 0x0);
        const u64 ap = reinterpret_cast<u64>(actor);
        r->w[7] = static_cast<u32>(ap);
        r->w[8] = static_cast<u32>(ap >> 32);
        const void* m = viewMtx(actor);
        sViewMtx = m;
        cp(r, 9, m, 0, 12);
        r->pad = static_cast<u32>(reinterpret_cast<u64>(m));
    }
};

const void* sPlayer = nullptr;  // PlayerActorHakoniwa published by the mailbox

// PlayerActionSlopeSlideControl::update(f32 x10, bool) — bool gates the calcMoveInput call.
HkTrampoline sSlope = [](TrampolineStatic(), void* self, f32 a0, f32 a1, f32 a2, f32 a3, f32 a4, f32 a5, f32 a6,
                         f32 a7, f32 a8, f32 a9, bool useInput) -> void {
    if (Rec* r = rec(SlopeIn, self)) {
        const f32 v[10] = {a0, a1, a2, a3, a4, a5, a6, a7, a8, a9};
        std::memcpy(&r->w[0], v, sizeof(v));
        r->w[10] = useInput;
        const void* input = rd<const void*>(self, 0x10);
        if (input)
            r->w[11] = rd<u8>(input, 0x98);
        cp(r, 12, self, 0x2c, 3);  // held ground normal
    }
    orig(self, a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, useInput);
};

// PlayerInput::calcMoveDirection(sead::Vector3f*, const sead::Vector3f&) const
HkTrampoline sMoveDir = [](TrampolineStatic(), const void* input, V3* out, const V3* up) -> bool {
    const bool ok = orig(input, out, up);
    if (Rec* r = rec(MoveDir, input)) {
        putV(r, 0, *out);
        putV(r, 3, *up);
        r->w[6] = ok;
        r->w[7] = rd<u8>(input, 0x98);
    }
    return ok;
};

struct Site {
    uintptr_t offset;
    u32 original;
};

bool check(const hk::ro::RoModule* module, const Site& s) {
    const auto text = module->text();
    if (text.size() < s.offset + 4)
        return false;
    return *reinterpret_cast<const u32*>(text.start() + s.offset) == s.original;
}

template <typename H>
u32 put(const hk::ro::RoModule* module, H& hook, const Site& s, u32 bit) {
    if (!check(module, s))
        return 0;
    return hook.installAtOffset(module, s.offset).failed() ? 0 : bit;
}

void dump() {
    auto& t = gKfrTrace;
    char path[64];
    std::snprintf(path, sizeof(path), "lk130:/lunakit130/kfrtrace_%u.bin", t.dumpCount);
    nn::fs::DeleteFile(path);
    const s64 size = 0x40 + static_cast<s64>(t.count) * sizeof(Rec);
    u32 res = nn::fs::CreateFile(path, size).GetInnerValueForDebug();
    nn::fs::FileHandle h;
    if (!res)
        res = nn::fs::OpenFile(&h, path, nn::fs::OpenMode_Write).GetInnerValueForDebug();
    if (!res) {
        res = nn::fs::WriteFile(h, 0, &t, size, nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush))
                  .GetInnerValueForDebug();
        nn::fs::CloseFile(h);
    }
    t.dumpResult = res;
    t.dumpCount++;
}

}  // namespace

namespace lunakit {

// Called once per frame from STAS::pollMailbox. Records the published player
// state inside the window and writes the buffer to the SD card once the
// window has passed (or when dumpReq is set).
void pollKfrTrace(const volatile f32* pos, const volatile f32* vel, f32 angle, const void* player) {
    auto& t = gKfrTrace;
    sPlayer = player;
    if (!t.enable)
        sViewMtx = nullptr;
    if (Rec* r = rec(Frame, nullptr)) {
        for (int i = 0; i < 3; i++) {
            const f32 p = pos[i], v = vel[i];
            std::memcpy(&r->w[i], &p, 4);
            std::memcpy(&r->w[3 + i], &v, 4);
        }
        std::memcpy(&r->w[6], &angle, 4);
        const void* m = sViewMtx;
        cp(r, 7, m, 0, 12);  // contents of the last getPlayerViewMtx pointer at mailbox time (no game call here)
        r->pad = static_cast<u32>(reinterpret_cast<u64>(m));
    }
    if (t.enable && curFrame() > t.hi) {
        t.enable = 0;
        t.dumpReq = 1;
    }
    if (t.dumpReq) {
        t.dumpReq = 0;
        dump();
    }
}

u32 installKfrTrace130() {
    auto& t = gKfrTrace;
    std::memcpy(t.magic, "LKKFRTR1", 8);
    t.version = 1;
    t.recSize = sizeof(Rec);
    t.cap = cCap;
    t.lo = 473;
    t.hi = 477;
    t.enable = 0;

    const auto* module = hk::ro::getMainModule();
    if (!module)
        return 0;
    u32 m = 0;
    m |= put(module, sUpdateCollider, {0x3d7eb0, 0xfc1b0fea}, 1u << 0);
    m |= put(module, sCollide, {0x3d2f30, 0xd10543ff}, 1u << 1);
    m |= put(module, sFindCollidePos, {0x3d3b30, 0xd101c3ff}, 1u << 2);
    m |= put(module, sArrowWorld, {0x39d900, 0x2d478801}, 1u << 3);
    m |= put(module, sCallback, {0x39ca20, 0x6db92beb}, 1u << 4);
    m |= put(module, sCrva, {0x3d4e30, 0xd102c3ff}, 1u << 5);
    m |= put(module, sUpdateNormalAndSnap, {0x3bade0, 0xd10203ff}, 1u << 6);
    m |= put(module, sCibc, {0x3b95d0, 0xd10143ff}, 1u << 7);
    m |= put(module, sIsOnGround, {0x50cff0, 0xd100c3ff}, 1u << 8);
    m |= put(module, sMoveInput, {0x3ee0f0, 0xd10343ff}, 1u << 9);
    m |= put(module, sSlope, {0x3bbce0, 0xd10483ff}, 1u << 10);
    m |= put(module, sMoveDir, {0x3f05d0, 0xf81e0ff3}, 1u << 11);
    t.installed = m;
    return m;
}

}  // namespace lunakit
