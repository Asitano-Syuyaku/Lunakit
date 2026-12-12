#include "custom/Install130.h"
#include "custom/Hook130.h"

#include "hk/hook/Trampoline.h"

#include "sead/gfx/seadGraphicsContextMTR.h"
#include "sead/gfx/seadProjection.h"
#include "sead/heap/seadDisposer.h"
#include "sead/prim/seadSafeString.h"

#include "al/Library/Clipping/FrustumRadar.h"
#include "al/Library/Collision/CollisionDirector.h"
#include "al/Library/Collision/CollisionPartsKeeperOctree.h"
#include "al/Library/Collision/CollisionPartsKeeperUtil.h"
#include "al/Library/Draw/GraphicsSystemInfo.h"
#include "al/Library/LiveActor/LiveActorKit.h"
#include "al/Library/Model/SimpleModelEnv.h"
#include "al/Library/Play/Draw/RenderVariables.h"
#include "al/Library/Projection/Projection.h"
#include "al/Library/Scene/Scene.h"
#include "al/Library/Shader/Block/UniformBlock.h"

#include "agl/common/aglDrawContext.h"
#include "agl/common/aglShaderProgram.h"
#include "agl/common/aglVertexBuffer.h"

#include "custom/al/Library/Collision/CustomKCollisionServer.h"

#include "devgui/windows/WindowHitboxes.h"
#include "helpers/ShaderHelper.h"

#include "compat/v130/GameFunctions.h"
#include "compat/v130/Reimpl.h"

namespace {
const al::CollisionDirector* director;
const agl::ShaderProgram* shader130;

HkTrampoline endInit130 = [](TrampolineStatic(), al::LiveActorKit* kit) -> void {
    shader130 = SEAD_INSTANCE(ShaderHelper)->getShaderProgram("lkRenderCollision");
    director = shader130 ? kit->getCollisionDirector() : nullptr;
    orig(kit);
};

static void drawNode(agl::DrawContext* drawCtx, const agl::ShaderProgram* shader, const al::FrustumRadar& radar,
                     const al::CollisionPartsKeeperOctree::OctNode* node) {
    for (const auto parts : node->collisionParts) {
        if (parts->mSpecialPurpose != nullptr)
            continue;

        if (!compat::v130::judgeInArea(&radar, parts->mBaseMtx.getTranslation(), parts->mBoundingSphereRange))
            continue;

        const auto server = reinterpret_cast<al::CustomKCollisionServer*>(parts->getKCollisionServer());
        server->draw(drawCtx, shader, parts);
    }

    for (s32 i = 0; i < 8; i++) {
        auto octant = node->octants[i];
        if (octant && compat::v130::judgeInAreaObb(&radar, &sead::Matrix34f::ident, octant->bounds))
            drawNode(drawCtx, shader, radar, octant);
    }
}

void drawCollision130(al::RenderVariables& renderVars, agl::RenderBuffer* renderBuffer) {
    LK_SCOPE(drawCollision130);
    if (!director || !WindowHitboxes::shouldDrawCollision())
        return;

    // L4: the C1 sail entry is still zero in this tree.
    alignas(al::FrustumRadar) unsigned char storage[sizeof(al::FrustumRadar)];
    compat::v130::game::bind<void (*)(void*)>(0x5babd0)(storage);
    auto& radar = *reinterpret_cast<al::FrustumRadar*>(storage);
    radar.calcFrustumArea(renderVars.mCamera.getMatrix(), renderVars.mProjection.getMtxStd(), renderVars.mNear, renderVars.mFar);

    auto drawContext = renderVars.mRenderInfo->drawContext;
    renderVars.mSimpleModelEnv->prepareModelDraw(renderVars.mRenderInfo->getViewIndex());

    // Render onto the LDR buffer, but with the HDR depth buffer
    auto origDepth = renderBuffer->mRenderTargetDepth;
    renderBuffer->mRenderTargetDepth = &renderVars.mDepthTarget;
    renderBuffer->bind(drawContext);
    renderVars.mViewport.apply(drawContext, *renderBuffer);

    sead::GraphicsContextMRT gfxContext;
    gfxContext.apply(drawContext);

    drawNode(drawContext, shader130, radar, &director->mRootOctree->mRoot);

    renderBuffer->mRenderTargetDepth = origDepth;
}

// B-draw: RenderVariables is at caller SP+0x2320, RenderBuffer in x28.
// Restore the caller's frame pointer before replaying L2:32.
__attribute__((naked)) void drawCollisionWrapper130() {
    asm volatile("stp x29, x30, [sp, #-32]!\n"
                 "mov x29, sp\n"
                 "stp x0, x1, [sp, #16]\n"
                 "add x0, sp, #2, lsl #12\n"
                 "add x0, x0, #0x340\n"
                 "mov x1, x28\n"
                 "bl %0\n"
                 "ldp x0, x1, [sp, #16]\n"
                 "ldp x29, x30, [sp], #32\n"
                 "ldur x1, [x29, #-0xb0]\n"
                 "ret\n"
                 :
                 : "X"(drawCollision130));
}
}  // namespace

bool lunakit::detail::installDrawer130() {
    return hookAt(31, endInit130) &&
           compat::applyPatch130(32, reinterpret_cast<uintptr_t>(&drawCollisionWrapper130));
}

bool lunakit::installCollisionAndExecute130() {
    using namespace detail;
    // Preflight the entire group, including the second word of L2:14.
    if (!compat::isV130() || !checkSites(3, 14) || !checkSites(31, 32) || !checkSites(41, 49))
        return false;

    return installServer130() && installActor130() && installLists130() && installDrawer130();
}
