"""Run the observer's speedup and clipping gates with host scene/nerve stubs."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
main = (root / "src/main.cpp").read_text()
camera = (root / "src/camera/ObserverCamera.cpp").read_text()

batch = main[main.index("struct ObserverBatch {"):main.index("HkTrampoline RunTasHook =")]
hook = main[main.index("HkTrampoline RunTasHook ="):main.index("static void updateObserver(al::Scene* scene) {")]
assert hook.index("ObserverBatch observerBatch;") < hook.index("runTasUpdates(")
assert "updateObserver(scene);" in main
defer = main[main.index("static void updateObserver(al::Scene* scene) {"):].split("\n}", 1)[0] + "\n}"
play = camera[camera.index("al::ClippingDirector* playingDirector()"):camera.index("ClipFrustum sFrustum;")]
clip = camera[camera.index("void updateClipped()"):camera.index("void clearClipped()")]
on_clip = camera[camera.index("void onClipDraw("):camera.index("void resetScene()")]

program = r"""
#include "camera/ObserverClippedDraw.h"
#include <atomic>
#include <cassert>
#include <typeinfo>

namespace al {
struct Nerve {virtual ~Nerve() = default;};
struct NerveKeeper {
    Nerve* mCurrentNerve = nullptr;
    int step = 1;
    bool pending = false;
    bool isNewNerve() const {return pending;}
    int getCurrentStep() const {return step;}
};
struct ClippingDirector {void* pad[3]{}; const void* holder = nullptr;};
struct Kit {
    ClippingDirector director;
    auto* getClippingDirector() {return &director;}
};
struct Scene {
    bool live = true;
    NerveKeeper keeper;
    Kit kit;
    auto* getNerveKeeper() {return &keeper;}
    auto* getLiveActorKit() {return &kit;}
};
struct Info {ClippingDirector* clippingDirector;};
struct LiveActor {
    Info* mSceneInfo;
    bool isClipped = true, isDead = false, isModelHidden = false;
    int draws = 0;
    auto* getFlags() {return this;}
};
}
namespace {
struct HakoniwaSequenceNrvPlayStage : al::Nerve {} sequencePlay;
struct StageSceneNrvPlay : al::Nerve {} stagePlay;
struct StageSceneNrvWarp : al::Nerve {} warp;
al::Scene sequence, first, last;
struct Data {bool mIsStageChanging = false, mIsStageEnding = false;} data;
auto* tryGetHakoniwaSequence() {return &sequence;}
auto* tryGetStageScene(al::Scene*) {return last.live ? &last : nullptr;}
auto* tryGetGameDataHolder(al::Scene*) {return &data;}
}
namespace ObserverCamera {
bool on = true, logFrames = false;
bool enabled() {return on;}
bool frameLogEnabled() {return logFrames;}
int updates = 0;
al::Scene* seen = nullptr;
void update(al::Scene* scene) {++updates; seen = scene;}
enum class Status {Following};
std::atomic<Status> sStatus{Status::Following};
bool sFrustumValid = true, inside = true;
struct Sphere {al::LiveActor* mLiveActor;};
SphereIndex<Sphere> sSpheres;
ClipRecords<al::LiveActor, 128> sClipped;
RemoveDraw originalAddDraw = [](al::LiveActor* a) {++a->draws;};
RemoveDraw originalRemoveDraw = [](al::LiveActor* a) {--a->draws;};
bool observerVisible(al::LiveActor*) {return inside;}
""" + play + clip + on_clip + r"""
}
namespace {
""" + batch + defer + r"""
using namespace ObserverCamera;
int main() {
    updateObserver(&first);
    assert(updates == 1 && seen == &first);
    {
        ObserverBatch batch;
        for (int i=0;i<100;++i) updateObserver(&first);
        updateObserver(&last);
        assert(updates == 1);
    }
    assert(updates == 2 && seen == &last && !ObserverBatch::active);
    {ObserverBatch empty;}
    assert(updates == 2);
    logFrames = true;
    {ObserverBatch batch; updateObserver(&last); updateObserver(&first); assert(updates == 4);}
    logFrames = false;
    auto earlyStop = [] {ObserverBatch batch; updateObserver(&last); return;};
    earlyStop();
    assert(updates == 5 && seen == &last);
    sequence.keeper.mCurrentNerve = &sequencePlay;
    last.keeper.mCurrentNerve = &stagePlay;
    struct Holder {int capacity=8,total=0; void* lists[4]{};} holder;
    last.kit.director.holder = &holder;
    al::Info info{&last.kit.director}, foreign{&first.kit.director};
    al::LiveActor actor{&info}, other{&foreign};
    updateClipped();
    assert(sSpheres.owns(&holder));
    onClipDraw(&actor);
    onClipDraw(&other);
    assert(actor.draws == 0 && other.draws == -1);
    inside = false;
    auto blocked = [&] {
        updateClipped();
        assert(actor.draws == 0);
        al::LiveActor ignored{&info};
        onClipDraw(&ignored);
        assert(ignored.draws == -1);
    };
    last.live = false; blocked(); last.live = true;
    data.mIsStageChanging = true; blocked(); data.mIsStageChanging = false;
    data.mIsStageEnding = true; blocked(); data.mIsStageEnding = false;
    last.keeper.pending = true; blocked(); last.keeper.pending = false;
    last.keeper.step = 0; blocked(); last.keeper.step = 1;
    last.keeper.mCurrentNerve = &warp; blocked(); last.keeper.mCurrentNerve = &stagePlay;
    sequence.keeper.mCurrentNerve = nullptr; blocked(); sequence.keeper.mCurrentNerve = &sequencePlay;
    updateClipped();
    assert(actor.draws == -1);
    inside = true;
    updateClipped();
    assert(actor.draws == 0);
    Holder replacement;
    last.kit.director.holder = &replacement;
    inside = false;
    updateClipped();
    assert(actor.draws == 0 && sSpheres.owns(&replacement));
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "test"
    subprocess.run(["clang++", "-std=c++20", "-fsanitize=address,undefined", "-I", root / "include",
                    "-x", "c++", "-", "-o", exe], check=True, text=True, input=program)
    subprocess.run([exe], check=True)
print("PASS: last movement per batch, per-movement diagnostics, live play and holder ownership")
