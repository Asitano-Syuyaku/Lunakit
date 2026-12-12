#pragma once

#include "game/Player/PlayerActorHakoniwa.h"

class GameDataHolderAccessor;

namespace PlayerHelper {
constexpr int ReloadPlacementFrame = 11;
void placeAfterReload(PlayerActorHakoniwa* player, const sead::Vector3f& pos, const sead::Quatf& quat, const sead::Vector3f& velocity);
void killPlayer(al::LiveActor* actor);

void killPlayer(PlayerActorHakoniwa* mainPlayer);

void warpPlayer(const char* stageName, GameDataHolderAccessor holder);
};  // namespace PlayerHelper
