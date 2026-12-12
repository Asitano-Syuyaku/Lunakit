#pragma once

namespace compat::v130::detail {
inline bool contains(const char* text, const char* key) {
    if (!*key)
        return true;
    for (; *text; ++text) {
        unsigned long i = 0;
        while (key[i] && text[i] == key[i])
            ++i;
        if (!key[i])
            return true;
    }
    return false;
}

inline float angleRate(float delta, bool nose) {
    float d = __builtin_fabsf(delta);
    if (d > 180)
        d = 360 - d;
    if (nose && d > 90)
        d = 180 - d;
    return 1 - d / (nose ? 90 : 180);
}

inline int roundedScore(float sum) {
    sum += .5f;
    return sum < 0 ? 0 : sum > 100 ? 100 : int(sum);
}

template <class T>
inline T* append(T** entries, int& count, T* value) {
    entries[count] = value;
    ++count;
    return value;
}
}  // namespace compat::v130::detail
