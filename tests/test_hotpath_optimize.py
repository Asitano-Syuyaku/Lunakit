#!/usr/bin/env python3
"""Verify Task 2 hot-path optimizations (correctness and measurable work reductions)."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def method(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


stas = (ROOT / 'src/smo-tas/STAS.cpp').read_text()
buttons = method((ROOT / 'include/smo-tas/Script.h').read_text(), 'enum Button')
indices = method((ROOT / 'lib/OdysseyHeaders/sead/controller/seadController.h').read_text(), 'enum PadIdx')
convert = method(stas, 'sead::BitFlag32 convertButtonsSTASToSead(')
input_src = (ROOT / 'src/helpers/InputHelper.cpp').read_text()
update_pad = method(input_src, 'void InputHelper::updatePadState()')
try_cont = method(input_src, 'bool InputHelper::tryGetContState(')
set_handheld = method(input_src, 'void InputHelper::setIsHandheldMode()')
prims_src = (ROOT / 'src/devgui/homemenu/HomeMenuPrims.cpp').read_text()
render_sensors = method(prims_src, 'void HomeMenuPrims::renderHitSensorCategory(')
devgui_hdr = (ROOT / 'include/devgui/DevGuiManager.h').read_text()
get_win_start = devgui_hdr.index('    template <class T>\n    T* getWindow(const char* sName)')
get_win_end = devgui_hdr.index('\n    int getWindowCount()', get_win_start)
get_win = devgui_hdr[get_win_start:get_win_end]
cache_start = devgui_hdr.index('    template <class T>\n    struct WindowCacheEntry')
cache_end = devgui_hdr.index('\n    bool mIsActive', cache_start)
cache_decl = devgui_hdr[cache_start:cache_end]
settings_src = (ROOT / 'src/devgui/settings/SettingsHooks.cpp').read_text()
control_hook = method(settings_src, 'HkTrampoline ControlHook =')
inf_player_src = (ROOT / 'src/devgui/categories/info/CategoryInfPlayer.cpp').read_text()
inf_update = method(inf_player_src, 'void CategoryInfPlayer::updateCat()')

program = r'''
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s32 = int32_t;
using f32 = float;
using ulong = unsigned long;
#define LK_SCOPE(x)

''' + buttons + r''';
namespace sead {
struct Vector3f { float x, y, z; };
struct Controller { ''' + indices + r'''; };
struct BitFlag64 {
    u64 bits;
    BitFlag64(u64 b = 0) : bits(b) {}
    operator u64() const { return bits; }
    bool isOnBit(int i) const { return (bits & (1ull << i)) != 0; }
    void setBit(int i) { bits |= 1ull << i; }
};
using BitFlag32 = BitFlag64;
}

''' + convert + r'''

static u64 convertReference(u64 stasPad) {
    u64 mask = 0;
    for (s32 i = 0; i <= cSTAS_DDown; i++) {
        if (stasPad & (1ull << i)) {
            if (i == cSTAS_A) mask |= 1ull << sead::Controller::cPadIdx_A;
            else if (i == cSTAS_B) mask |= 1ull << sead::Controller::cPadIdx_B;
            else if (i == cSTAS_X) mask |= 1ull << sead::Controller::cPadIdx_X;
            else if (i == cSTAS_Y) mask |= 1ull << sead::Controller::cPadIdx_Y;
            else if (i == cSTAS_LeftStick) mask |= 1ull << sead::Controller::cPadIdx_1;
            else if (i == cSTAS_RightStick) mask |= 1ull << sead::Controller::cPadIdx_2;
            else if (i == cSTAS_L) mask |= 1ull << sead::Controller::cPadIdx_L;
            else if (i == cSTAS_R) mask |= 1ull << sead::Controller::cPadIdx_R;
            else if (i == cSTAS_ZL) mask |= 1ull << sead::Controller::cPadIdx_ZL;
            else if (i == cSTAS_ZR) mask |= 1ull << sead::Controller::cPadIdx_ZR;
            else if (i == cSTAS_Plus) mask |= (1ull << sead::Controller::cPadIdx_Plus) | (1ull << sead::Controller::cPadIdx_Start);
            else if (i == cSTAS_Minus) mask |= 1ull << sead::Controller::cPadIdx_Minus;
            else if (i == cSTAS_DLeft) mask |= 1ull << sead::Controller::cPadIdx_Left;
            else if (i == cSTAS_DUp) mask |= 1ull << sead::Controller::cPadIdx_Up;
            else if (i == cSTAS_DRight) mask |= 1ull << sead::Controller::cPadIdx_Right;
            else if (i == cSTAS_DDown) mask |= 1ull << sead::Controller::cPadIdx_Down;
        }
    }
    return mask;
}

// 2. DevGuiManager::getWindow<T> O(1) cache test
static int gStrCmpCount = 0;
namespace al {
bool isEqualString(const char* a, const char* b) {
    ++gStrCmpCount;
    return std::strcmp(a, b) == 0;
}
}
struct WindowBase {
    const char* name;
    const char* getWindowName() const { return name; }
};
struct WinA : WindowBase {};
struct WinB : WindowBase {};
struct DevGuiManagerTest {
    struct List {
        std::vector<WindowBase*> items;
        struct Iter {
            WindowBase** p;
            WindowBase& operator*() const { return **p; }
            Iter& operator++() { ++p; return *this; }
            bool operator!=(const Iter& o) const { return p != o.p; }
        };
        Iter begin() { return {items.data()}; }
        Iter end() { return {items.data() + items.size()}; }
    } mWindows;
''' + get_win.replace('DevGuiManager', 'DevGuiManagerTest') + '\n' + cache_decl.replace('DevGuiManager', 'DevGuiManagerTest') + r'''
};

// 3. InputHelper single GetNpadStyleSet(0) test
namespace nn::hid {
enum class NpadStyleTag : u64 { NpadStyleFullKey = 0, NpadStyleHandheld = 1, NpadStyleJoyDual = 2, NpadStyleJoyLeft = 3, NpadStyleJoyRight = 4 };
struct NpadStyleSet { u64 bits = 0; bool Test(u64 bit) const { return (bits & (1ull << bit)) != 0; } };
struct NpadBaseState { int tag = 0; };
struct NpadFullKeyState : NpadBaseState {};
struct NpadHandheldState : NpadBaseState {};
struct NpadJoyDualState : NpadBaseState {};
struct NpadJoyLeftState : NpadBaseState {};
struct NpadJoyRightState : NpadBaseState {};
struct KeyboardState {};
struct MouseState {};
static int styleCalls0 = 0, styleCalls20 = 0, stateReads = 0;
static u64 port0Style = 0, port20Style = 0;
NpadStyleSet GetNpadStyleSet(ulong port) {
    if (port == 0) { ++styleCalls0; return {port0Style}; }
    ++styleCalls20;
    return {port20Style};
}
template <class S> void GetNpadState(S* s, ulong port) { ++stateReads; s->tag = int(port) + 1; }
void GetKeyboardState(KeyboardState*) {}
void GetMouseState(MouseState*) {}
}
struct DevGuiManager {
    static inline bool active = false;
    static DevGuiManager* instance() { static DevGuiManager d; return &d; }
    bool isMenuActive() const { return active; }
};
struct InputHelper {
    static inline nn::hid::NpadBaseState curControllerState{}, prevControllerState{};
    static inline nn::hid::KeyboardState curKeyboardState{}, prevKeyboardState{};
    static inline nn::hid::MouseState curMouseState{}, prevMouseState{};
    static inline ulong selectedPort = -1;
    static inline ulong selectedStylePort = -1;
    static inline nn::hid::NpadStyleSet selectedStyleSet{};
    static inline bool isReadInput = false, hasControllerState = false, toggleInput = false;
    static void setPort(ulong p) { selectedPort = p; }
    static bool isHoldR() { return false; }
    static bool isHoldZR() { return false; }
    static bool isPressZL() { return false; }
    static void updatePadState();
    static bool tryGetContState(nn::hid::NpadBaseState* state, ulong port);
    static void setIsHandheldMode();
};
''' + update_pad + '\n' + try_cont + '\n' + set_handheld + r'''

// 4. HomeMenuPrims squared-distance culling test
namespace al {
struct HitSensorKeeper {};
struct LiveActor {
    int* mPoseKeeper = nullptr;
    HitSensorKeeper* mHitSensorKeeper = nullptr;
    sead::Vector3f pos{};
    HitSensorKeeper* getHitSensorKeeper() { return mHitSensorKeeper; }
};
struct LiveActorGroup { int mActorCount = 0; LiveActor** mActors = nullptr; };
struct LiveActorKit { LiveActorGroup* mLiveActorGroupAllActors = nullptr; };
struct Scene { LiveActorKit* mLiveActorKit = nullptr; };
const sead::Vector3f& getTrans(const LiveActor* a) { return a->pos; }
}
struct PlayerActorBase : al::LiveActor {};
static PlayerActorBase gPlayerBase;
PlayerActorBase* tryGetPlayerActor() { return &gPlayerBase; }
bool isInStageScene() { return true; }
enum PrimMenuCategories { PrimMenuCat_HITSENSOR = 0 };
enum HitSensorRenderTypes { HitSensorType_NONE = 0 };
struct PrimEntry { bool val; bool isTrue() const { return val; } };
struct PrimMenuSettings {
    PrimEntry draw{true}, cat1{true};
    PrimEntry* getSettingEntryByName(const char*) { return &draw; }
    int getTotalSettingsInCat(PrimMenuCategories) { return 2; }
    PrimEntry* getSettingEntryInCat(int, PrimMenuCategories) { return &cat1; }
};
struct PrimitiveQueue {
    struct Call { al::HitSensorKeeper* k; float alpha; };
    std::vector<Call> calls;
    void pushHitSensorKeeper(al::HitSensorKeeper* k, HitSensorRenderTypes, float alpha) { calls.push_back({k, alpha}); }
};
struct HomeMenuPrims {
    PrimMenuSettings* mSettings;
    float mMaxDist = 500.f;
    void renderHitSensorCategory(al::Scene* scene, PrimitiveQueue* queue);
};
''' + render_sensors + r'''

// 5. CategoryInfPlayer::updateCat early-out test
static int gPlayerLookups = 0, gQuatCalls = 0;
struct PoseKeeper {
    sead::Vector3f trans{1, 2, 3};
    int quat = 0;
    const int* getQuatPtr() const { return &quat; }
    const sead::Vector3f& getTrans() const { return trans; }
};
namespace MathHelper {
sead::Vector3f QuatToEuler(const int*) { ++gQuatCalls; return {0.f, 1.5f, 0.f}; }
}
struct InfPlayerActor { PoseKeeper* mPoseKeeper; };
static PoseKeeper gPose;
static InfPlayerActor gInfActor{&gPose};
struct CategoryInfPlayer {
    bool mFixedOrigin = false;
    sead::Vector3f mRelativeTrans{};
    float mRelativeAngle = 0.f;
    void setRelativeAxes(sead::Vector3f t, float a) { mRelativeTrans = t; mRelativeAngle = a; }
    static InfPlayerActor* tryGetPlayerActor() { ++gPlayerLookups; return &gInfActor; }
    void updateCat();
};
''' + inf_update.replace('PlayerActorBase*', 'InfPlayerActor*') + r'''

// 6. ControlHook lazy player lookup test
struct StageScene {};
struct PlayerCapActionHistory { int cleared = 0; };
struct PlayerWallActionHistory { int resets = 0; void reset() { ++resets; } };
struct PlayerActorHakoniwa { PlayerCapActionHistory* mCapActionHistory; PlayerWallActionHistory* mWallActionHistory; };
struct MapMini { bool mIsAlive = false; void end() {} };
struct StageSceneLayout { MapMini* mMapMini; bool isWait() { return false; } void end() {} };
static int gControlPlayerReads = 0, gOrigCalls = 0;
static PlayerCapActionHistory gCapHist;
static PlayerWallActionHistory gWallHist;
static PlayerActorHakoniwa gHak{&gCapHist, &gWallHist};
static MapMini gMapMini;
static StageSceneLayout gLayout{&gMapMini};
PlayerActorHakoniwa* tryGetPlayerActorHakoniwa(StageScene*) { ++gControlPlayerReads; return &gHak; }
void clearLimits(PlayerCapActionHistory* h) { ++h->cleared; }
void orig(StageScene*) { ++gOrigCalls; }
namespace al { bool isPlayingBgm(StageScene*) { return false; } void stopAllBgm(StageScene*, int) {} }
namespace edit {
struct L { int StageScene_mStageSceneLayout = 0; } l, *layout = &l;
template <class T> T field(StageScene*, int) { return &gLayout; }
}
struct DevGuiSettings {
    bool infCap = false, clearWall = false, hud = true, music = true;
    bool getStateByName(const char* s) const {
        if (!std::strcmp(s, "Infinite Cap Bounce")) return infCap;
        if (!std::strcmp(s, "Clear Wall Jump Limits")) return clearWall;
        if (!std::strcmp(s, "Display HUD")) return hud;
        if (!std::strcmp(s, "Play Music")) return music;
        return false;
    }
} gSettings;
struct DevGuiMgrCtrl {
    static DevGuiMgrCtrl* instance() { static DevGuiMgrCtrl m; return &m; }
    DevGuiSettings* getSettings() { return &gSettings; }
};
#define HkTrampoline auto
#define TrampolineStatic() int
''' + control_hook.replace('DevGuiManager::instance()', 'DevGuiMgrCtrl::instance()') + r''';

int main() {
    // Test 1: Exhaustive 65,536-input equivalence + high-bit masking + benchmark
    for (u32 b = 0; b < 65536u; ++b) {
        assert(static_cast<u64>(convertButtonsSTASToSead(b)) == convertReference(b));
    }
    for (int bit = 16; bit < 64; ++bit) {
        const u64 mixed = (1ull << bit) | 0x8401;
        assert(static_cast<u64>(convertButtonsSTASToSead(mixed)) == convertReference(mixed));
    }
    assert(static_cast<u64>(convertButtonsSTASToSead(0xffff000000000000ull)) == 0);
    assert(static_cast<u64>(convertButtonsSTASToSead(0xffffffffffffffffull)) == convertReference(0xffffu));

    volatile u64 sink = 0;
    constexpr int iters = 200;
    auto t0 = std::chrono::steady_clock::now();
    for (int r = 0; r < iters; ++r)
        for (u32 b = 0; b < 65536u; ++b)
            sink += convertReference(b);
    auto t1 = std::chrono::steady_clock::now();
    for (int r = 0; r < iters; ++r)
        for (u32 b = 0; b < 65536u; ++b)
            sink += static_cast<u64>(convertButtonsSTASToSead(b));
    auto t2 = std::chrono::steady_clock::now();
    const auto refUs = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
    const auto optUs = std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count();
    std::printf("BENCH convertButtonsSTASToSead (13.1M calls): old=%lldus new=%lldus speedup=%.2fx\n",
                static_cast<long long>(refUs), static_cast<long long>(optUs),
                optUs > 0 ? double(refUs) / double(optUs) : 0.0);

    // Test 2: DevGuiManager::getWindow<T> O(1) cache hits with 0 strcmp on repeated calls
    DevGuiManagerTest mgr;
    WinA winA{"WindowA"};
    WinB winB{"WindowB"};
    WindowBase fillers[12] = {{"F0"},{"F1"},{"F2"},{"F3"},{"F4"},{"F5"},{"F6"},{"F7"},{"F8"},{"F9"},{"F10"},{"F11"}};
    for (auto& f : fillers) mgr.mWindows.items.push_back(&f);
    mgr.mWindows.items.push_back(&winA);
    mgr.mWindows.items.push_back(&winB);
    const char* keyB = winB.name;
    gStrCmpCount = 0;
    assert(mgr.getWindow<WinB>(keyB) == &winB && gStrCmpCount == 14);
    gStrCmpCount = 0;
    for (int i = 0; i < 100; ++i)
        assert(mgr.getWindow<WinB>(keyB) == &winB);
    assert(gStrCmpCount == 0);
    // Different buffer with identical string still hits cache with 1 strcmp (not 14).
    char dynKey[] = "WindowB";
    assert(mgr.getWindow<WinB>(dynKey) == &winB && gStrCmpCount == 1);
    WinB second{"Second"};
    mgr.mWindows.items.push_back(&second);
    assert(mgr.getWindow<WinB>("Second") == &second);
    assert(mgr.getWindow<WinB>("Missing") == nullptr);
    assert(mgr.getWindow<WinB>(keyB) == &winB);
    // Distinct manager instance never reuses another manager's pointer.
    DevGuiManagerTest otherMgr;
    assert(otherMgr.getWindow<WinB>(keyB) == nullptr);

    // Test 3: InputHelper calls GetNpadStyleSet(0) once in docked/Pro mode, falls back to 0x20 in handheld.
    nn::hid::port0Style = 1ull << static_cast<u64>(nn::hid::NpadStyleTag::NpadStyleFullKey);
    nn::hid::port20Style = 0;
    nn::hid::styleCalls0 = nn::hid::styleCalls20 = nn::hid::stateReads = 0;
    InputHelper::updatePadState();
    assert(InputHelper::selectedPort == 0 && InputHelper::hasControllerState);
    assert(nn::hid::styleCalls0 == 1 && nn::hid::styleCalls20 == 0 && nn::hid::stateReads == 1);

    nn::hid::port0Style = 0;
    nn::hid::port20Style = 1ull << static_cast<u64>(nn::hid::NpadStyleTag::NpadStyleHandheld);
    nn::hid::styleCalls0 = nn::hid::styleCalls20 = nn::hid::stateReads = 0;
    InputHelper::updatePadState();
    assert(InputHelper::selectedPort == 0x20 && InputHelper::hasControllerState);
    assert(nn::hid::styleCalls0 == 1 && nn::hid::styleCalls20 == 1 && nn::hid::stateReads == 1);

    nn::hid::port20Style = 0;
    InputHelper::updatePadState();
    assert(!InputHelper::hasControllerState && nn::hid::stateReads == 1);
    nn::hid::port0Style = 1ull << static_cast<u64>(nn::hid::NpadStyleTag::NpadStyleJoyDual);
    InputHelper::updatePadState();
    assert(InputHelper::selectedPort == 0 && InputHelper::hasControllerState && nn::hid::stateReads == 2);

    // Test 4: HomeMenuPrims squared-distance culling exact equivalence
    int poseDummy = 1;
    al::HitSensorKeeper k1, k2, k3;
    al::LiveActor a1{&poseDummy, &k1, {300.f, 0.f, 0.f}};     // dist 300 < 500 -> drawn
    al::LiveActor a2{&poseDummy, &k2, {500.f, 0.f, 0.f}};     // dist 500 -> excluded
    al::LiveActor a3{&poseDummy, &k3, {300.f, 400.f, 1.f}};   // dist > 500 -> excluded
    al::LiveActor* actorArr[] = {&a1, &a2, &a3};
    al::LiveActorGroup grp{3, actorArr};
    al::LiveActorKit kit{&grp};
    al::Scene scene{&kit};
    gPlayerBase.pos = {0.f, 0.f, 0.f};
    PrimMenuSettings primSet;
    HomeMenuPrims prims{&primSet, 500.f};
    PrimitiveQueue q;
    prims.renderHitSensorCategory(&scene, &q);
    assert(q.calls.size() == 1 && q.calls[0].k == &k1);
    assert(std::fabs(q.calls[0].alpha - (1.f - 300.f / 500.f) * 0.45f) < 1e-6f);

    // Test 5: CategoryInfPlayer::updateCat skips work when menu closed or origin fixed
    CategoryInfPlayer inf;
    DevGuiManager::active = false;
    inf.updateCat();
    assert(gPlayerLookups == 0 && gQuatCalls == 0);
    DevGuiManager::active = true;
    inf.mFixedOrigin = true;
    inf.updateCat();
    assert(gPlayerLookups == 0 && gQuatCalls == 0);
    inf.mFixedOrigin = false;
    inf.updateCat();
    assert(gPlayerLookups == 1 && gQuatCalls == 1 && inf.mRelativeAngle == 1.5f && inf.mRelativeTrans.x == 1.f);

    // Test 6: ControlHook skips tryGetPlayerActorHakoniwa when both cheats are off
    StageScene st;
    gSettings.infCap = false; gSettings.clearWall = false;
    ControlHook(0, &st);
    assert(gControlPlayerReads == 0 && gCapHist.cleared == 0 && gWallHist.resets == 0 && gOrigCalls == 1);
    gSettings.infCap = true;
    ControlHook(0, &st);
    assert(gControlPlayerReads == 1 && gCapHist.cleared == 1 && gWallHist.resets == 0 && gOrigCalls == 2);
    gSettings.infCap = false; gSettings.clearWall = true;
    ControlHook(0, &st);
    assert(gControlPlayerReads == 2 && gCapHist.cleared == 1 && gWallHist.resets == 1 && gOrigCalls == 3);

    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'opt'
    subprocess.run(['clang++', '-O2', '-std=c++20', '-x', 'c++', '-', '-o', str(exe)],
                   input=program, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: all Task 2 hot-path optimizations verified')
