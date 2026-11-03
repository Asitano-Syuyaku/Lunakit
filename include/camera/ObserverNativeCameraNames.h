#pragma once
#include <cstring>

inline bool isObserverNativeCameraSupported(const char* name) {
    return name && (std::strcmp(name,"制限付きフォロー") == 0 || std::strcmp(name,"制限付き平行") == 0);
}
