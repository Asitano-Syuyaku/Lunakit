#include "primitives/PrimitiveQueue.h"

#include "sead/gfx/seadCamera.h"
#include "compat/Layout.h"
#include "compat/v130/GameFunctions.h"
#include "compat/v130/Reimpl.h"
#include "sead/heap/seadDisposer.h"
#include "sead/heap/seadHeapMgr.h"

#include "al/Library/Camera/CameraUtil.h"
#include "al/Library/Nerve/Nerve.h"
#include "al/Library/Nerve/NerveUtil.h"
#include "al/Library/System/GameSystemInfo.h"

#include "agl/common/aglDrawContext.h"

#include "game/Sequence/HakoniwaSequence.h"

#include <typeinfo>

#include "helpers/GetHelper.h"

PrimitiveQueue::PrimitiveQueue(sead::Heap* heap) {
    mHeap = heap;
    sead::ScopedCurrentHeapSetter setter(mHeap);
    if (compat::isV130()) {
        mDrawEntries = drawEntries<true>;
        compat::v130::tryAllocBuffer(&mRenderQueue, mMaxQueueSize, mHeap, sizeof(void*));
    } else {
        mDrawEntries = drawEntries<false>;
        mRenderQueue.tryAllocBuffer(mMaxQueueSize, mHeap);
    }
}

void PrimitiveQueue::render() {
    LK_SCOPE(PrimitiveQueue_render);
    if (mRenderQueue.isEmpty())
        return;

    HakoniwaSequence* seq = tryGetHakoniwaSequence();
    if (!seq) {
        emptyQueue();
        return;
    }

    al::Scene* curScene = tryGetScene(seq);
    const al::Nerve* currentNerve = al::getCurrentNerve(static_cast<al::Sequence*>(seq));
    const char* sceneNrv = typeid(*currentNerve).name();

    // Check if the scene exists and if the current sequence nerve is save
    if (!isInScene(curScene) || strstr(sceneNrv, "Destroy") || strstr(sceneNrv, "DemoOpening")) {
        emptyQueue();
        return;
    }

    // getDrawInfo() is at same offset in both versions
    agl::DrawContext* drawContext = static_cast<HakoniwaSequence*>(seq)->getDrawInfo()->drawContext;
    mDrawEntries(*this, curScene, drawContext);
    mRenderQueue.clear();
}

template <bool V130>
void PrimitiveQueue::drawEntries(PrimitiveQueue& queue, al::Scene* curScene, agl::DrawContext* drawContext) {
    const auto& cam = al::getLookAtCamera(curScene, 0);
    const auto& proj = al::getProjectionSead(curScene, 0);
    sead::PrimitiveRenderer* renderer;
    if constexpr (V130) {
        using namespace compat::v130;
        renderer = *game::bind<sead::PrimitiveRenderer**>(compat::layout130.PrimitiveRenderer_sInstance);
        setDrawContext(&renderer->mDrawer, drawContext);
        setCamera(renderer, cam);
        // N3 n21, sead::Projection::getDeviceProjectionMatrix.
        setProjection(renderer, proj, game::bind<DeviceMatrix>(0x967d30));
        setModelMatrix(renderer, sead::Matrix34f::ident);
    } else {
        renderer = sead::PrimitiveRenderer::instance();
        renderer->mDrawer.setDrawContext(drawContext);
        renderer->setCamera(cam);
        renderer->setProjection(proj);
        renderer->setModelMatrix(sead::Matrix34f::ident);
    }

    for (int i = 0; i < queue.mRenderQueue.size(); ++i) {
        auto* entry = queue.mRenderQueue[i];
        if constexpr (V130) {
            compat::v130::begin(renderer);
            entry->render130(renderer);
            delete entry;
            compat::v130::end(renderer);
        } else {
            renderer->begin();
            entry->render();
            delete entry;
            renderer->end();
        }
    }
}

void PrimitiveQueue::emptyQueue() {
    if (mRenderQueue.isEmpty())
        return;

    for (int i = 0; i < mRenderQueue.size(); i++) {
        auto* entry = mRenderQueue.at(i);
        delete entry;
    }

    mRenderQueue.clear();
}
