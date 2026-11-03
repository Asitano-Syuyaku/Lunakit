#pragma once

#include <algorithm>
#include <cmath>

// Value-only follow calculation. No game object or engine pointer is retained.
namespace ObserverFollow {
struct Vec { float x, y, z; };
struct Input { float x = 0, y = 0; bool zoomIn = false, zoomOut = false, reset = false; };
struct State { float yaw = 0, pitch = 0, distance = 0, actualDistance = 0; bool initialized = false; };
struct Pose { Vec eye, at; };
struct ReadyGate {
    unsigned consecutive = 0;
    bool update(bool ready) {
        if (!ready) { consecutive = 0; return false; }
        if (consecutive < 10) ++consecutive;
        return consecutive >= 10;
    }
};
constexpr float pi = 3.14159265358979323846f;
inline float clamp(float n, float a, float b) { return std::max(a, std::min(b, n)); }
inline float length(Vec v) { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }
inline float targetHeight(float playerY, bool hit, float hitDistance) {
    return hit ? playerY+30.f+clamp(hitDistance-20.f,0.f,70.f) : playerY+100.f;
}
inline void reset(State& state) { state.initialized = false; }
inline bool initialize(State& s, Vec eye, Vec at) {
    Vec delta{eye.x-at.x, eye.y-at.y, eye.z-at.z};
    float distance = length(delta);
    if (!std::isfinite(distance) || distance < 0.001f) { reset(s); return false; }
    s.yaw = std::atan2(delta.x, delta.z);
    s.pitch = clamp(std::asin(clamp(delta.y/distance, -1.f, 1.f)), -30.f*pi/180.f, 70.f*pi/180.f);
    s.distance = clamp(distance, 150.f, 2500.f);
    s.actualDistance = s.distance;
    s.initialized = true;
    return true;
}
inline Pose desired(State& s, Vec player, Input input, float sensitivity) {
    sensitivity = clamp(sensitivity, .25f, 2.f);
    s.yaw -= input.x * pi / 60.f * sensitivity;
    s.pitch = clamp(s.pitch + input.y * (2.f*pi/3.f) / 60.f * sensitivity, -30.f*pi/180.f, 70.f*pi/180.f);
    s.distance = clamp(s.distance + (float(input.zoomOut) - float(input.zoomIn)) * 10.f, 150.f, 2500.f);
    Vec at{player.x, player.y+100.f, player.z};
    float horizontal = std::cos(s.pitch);
    Vec direction{std::sin(s.yaw)*horizontal, std::sin(s.pitch), std::cos(s.yaw)*horizontal};
    return {{at.x+direction.x*s.distance, at.y+direction.y*s.distance, at.z+direction.z*s.distance}, at};
}
inline Pose resolve(State& s, Pose desiredPose, bool hit, float hitDistance) {
    Vec delta{desiredPose.eye.x-desiredPose.at.x, desiredPose.eye.y-desiredPose.at.y, desiredPose.eye.z-desiredPose.at.z};
    const float desiredDistance = length(delta);
    if (!std::isfinite(desiredDistance) || desiredDistance < 0.001f) return desiredPose;
    float limit = hit && std::isfinite(hitDistance) ? clamp(hitDistance-30.f, 10.f, desiredDistance) : desiredDistance;
    if (limit < s.actualDistance) s.actualDistance = limit;
    else s.actualDistance += (limit-s.actualDistance)*.15f;
    float scale = s.actualDistance/desiredDistance;
    return {{desiredPose.at.x+delta.x*scale, desiredPose.at.y+delta.y*scale, desiredPose.at.z+delta.z*scale}, desiredPose.at};
}
}
