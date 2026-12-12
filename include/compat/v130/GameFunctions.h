#pragma once
#include "hk/ro/RoUtil.h"

namespace compat::v130::game {
using Bytes = unsigned char*;

inline auto base() {
    return hk::ro::getMainModule()->range().start();
}

// L1-final high, including the alternate paths. No static initialization.
template <class T>
inline T bind(unsigned offset) {
    return reinterpret_cast<T>(base() + offset);
}

inline Bytes heapMgr() {
    return *bind<Bytes*>(0x14ae098);
}

inline Bytes drawMgr() {
    return *bind<Bytes*>(0x14ade08);
}  // B-draw, vptr main+0x1352778

inline Bytes switchHeap(Bytes mgr, Bytes heap) {
    return bind<Bytes (*)(Bytes, Bytes)>(0x9564f0)(mgr, heap);
}

inline void clearPaired(Bytes p) {
    bind<void (*)(Bytes)>(0x3d0de0)(p);
}

inline Bytes scene() {
    return bind<Bytes (*)()>(0x4e51d0)();
}

inline float farPlane(Bytes p) {
    return bind<float (*)(Bytes)>(0x5b7990)(p);
}

inline float power(float x, float e) {
    return bind<float (*)(float, float)>(0xa28630)(x, e);
}

inline Bytes allocate(long n, Bytes heap, int align) {
    // N3: the GOT contains the address of the imported std::nothrow.
    return bind<Bytes (*)(long, Bytes, int, Bytes)>(0x93eb50)(n, heap, align, *bind<Bytes*>(0x1360a50));
}

inline bool area(Bytes p, Bytes v, float radius, float a, float b) {
    return bind<bool (*)(Bytes, Bytes, float, float, float)>(0x5badb0)(p, v, radius, a, b);
}

inline bool obb(Bytes p, Bytes m, Bytes box, float a, float b) {
    return bind<bool (*)(Bytes, Bytes, Bytes, float, float)>(0x5bb090)(p, m, box, a, b);
}

inline Bytes rotation(Bytes p) {
    return bind<Bytes (*)(Bytes)>(0x66dc00)(p);
}

inline const char* model(Bytes p) {
    return bind<const char* (*)(Bytes)>(0x664a30)(p);
}

inline bool equal(const char* a, const char* b) {
    return bind<bool (*)(const char*, const char*)>(0x58d280)(a, b);
}

template <int I, class R = void, class... A>
inline R virtualCall(Bytes p, A... a) {
    using Fn = R (*)(Bytes, A...);
    return (*reinterpret_cast<Fn**>(p))[I](p, a...);
}
}  // namespace compat::v130::game
