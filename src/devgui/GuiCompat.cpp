#include "devgui/GuiCompat.h"

#include "compat/v130/GameFunctions.h"
#include "al/Library/Yaml/ByamlIter.h"
#include "al/Library/Yaml/Writer/ByamlWriter.h"
#include "game/Npc/FukuwaraiFaceParts.h"
#include "game/Npc/FukuwaraiWatcher.h"

namespace gui {
using namespace compat::v130;
using game::bind;

decltype(&compat::v130::findStateInfo) findStateInfo;
decltype(&getSceneResourceHeap) sceneHeap;
decltype(&setMoveGoingStart) railStart;
decltype(&setMoveGoingEnd) railEnd;
decltype(&getFar) farPlane;
decltype(&judgeInArea) inArea;
void (*initRadar)(void*);
LayoutToWorld screenToWorld;

static decltype(&tryAllocBuffer) allocate;
static decltype(&addFloat) writeFloat;
static PartScore score;
static float (*distanceRate)(const FukuwaraiFaceParts*);
static decltype(&calcScoreAngleRate) angleRate;
static int (*total)(const FukuwaraiWatcher*);
static al::ByamlIter (*keyChild)(const al::ByamlIter*, const char*);
static al::ByamlIter (*indexChild)(const al::ByamlIter*, int);

// D2-open: the inlined getters return an invalid iterator on failure.
// Keep the game's conversion of a BYML null to (base, nullptr).
template <typename Key, unsigned Offset>
static al::ByamlIter child(const al::ByamlIter* parent, Key key) {
    al::ByamlIter result;
    using TryGet = bool (*)(const al::ByamlIter*, al::ByamlIter*, Key);
    if (!bind<TryGet>(Offset)(parent, &result, key))
        return {};
    return result;
}

// L1-final (100), L4-medium (130 radar and scores), N3-reimpl (layout projection).
void initBindings(bool v130) {
    initRadar = bind<decltype(initRadar)>(v130 ? 0x5babd0 : 0x843540);
    score = bind<PartScore>(v130 ? 0x33f940 : 0x392d08);
    distanceRate = bind<decltype(distanceRate)>(v130 ? 0x33fd00 : 0x3930b8);
    if (v130) {
        findStateInfo = compat::v130::findStateInfo;
        sceneHeap = getSceneResourceHeap;
        railStart = setMoveGoingStart;
        railEnd = setMoveGoingEnd;
        farPlane = getFar;
        inArea = judgeInArea;
        screenToWorld = [](auto* out, const auto* camera, const auto& pos, float depth) {
            calcWorldPosFromScreenPos(out, camera, pos, depth, bind<LayoutToWorld>(0x74f320));
        };
        allocate = tryAllocBuffer;
        writeFloat = addFloat;
        angleRate = calcScoreAngleRate;
        total = [](const FukuwaraiWatcher* watcher) { return calcTotalScore(watcher, score); };
        keyChild = child<const char*, 0x7b5400>;
        indexChild = child<int, 0x7b51f0>;
    } else {
        findStateInfo = bind<decltype(findStateInfo)>(0x959a28);
        sceneHeap = bind<decltype(sceneHeap)>(0x936e5c);
        railStart = bind<decltype(railStart)>(0x9c3710);
        railEnd = bind<decltype(railEnd)>(0x9c3718);
        farPlane = bind<decltype(farPlane)>(0x83bdd0);
        inArea = bind<decltype(inArea)>(0x8440d8);
        screenToWorld = bind<LayoutToWorld>(0x9d1620);
        allocate = bind<decltype(allocate)>(0x72e280);
        writeFloat = bind<decltype(writeFloat)>(0xa3048c);
        angleRate = bind<decltype(angleRate)>(0x393018);
        total = bind<decltype(total)>(0x395830);
        keyChild = bind<decltype(keyChild)>(0xa2c1bc);
        indexChild = bind<decltype(indexChild)>(0xa2c058);
    }
}
}  // namespace gui

// Local definitions also cover the GUI's custom stage loader and actor
// inspectors, whose translation units call the original methods directly.
bool sead::PtrArrayImpl::tryAllocBuffer(int count, sead::Heap* heap, int alignment) {
    return gui::allocate(this, count, heap, alignment);
}
al::ByamlIter al::ByamlIter::getIterByKey(const char* key) const { return gui::keyChild(this, key); }
al::ByamlIter al::ByamlIter::getIterByIndex(int index) const { return gui::indexChild(this, index); }
void al::ByamlWriter::addFloat(const char* key, float value) { gui::writeFloat(this, key, value); }
float FukuwaraiFaceParts::calcScore(bool mario) const { return gui::score(this, mario); }
float FukuwaraiFaceParts::calcScoreDistRate() const { return gui::distanceRate(this); }
float FukuwaraiFaceParts::calcScoreAngleRate() const { return gui::angleRate(this); }
int FukuwaraiWatcher::calcTotalScore() const { return gui::total(this); }
