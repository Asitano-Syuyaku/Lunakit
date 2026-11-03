#pragma once
#include <cstring>

// Factory names whose posers write only to themselves (1.0.0 static check):
// CameraPoserFollowLimit, CameraPoserFix and CameraPoserEntrance.
inline bool isObserverNativeCameraSupported(const char* name) {
    if (!name) return false;
    static const char* const supported[] = {"制限付きフォロー","制限付き平行","固定","完全固定","スタート"};
    for (const char* entry : supported)
        if (std::strcmp(name,entry) == 0) return true;
    return false;
}
