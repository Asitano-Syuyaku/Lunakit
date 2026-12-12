#ifdef LUNAKIT_PROFILE
#include "hk/svc/api.h"
#include <cstdio>

namespace lkProfile {
using Tick = unsigned long long;
#define LK_NAME(name) #name,
static constexpr const char* names[] = { LK_POINTS(LK_NAME) };
#undef LK_NAME
struct Sample {
    Tick pending, total, peak;
};
static Sample samples[static_cast<unsigned>(Point::Count)];

static Tick svcGetSystemTick() {
    register Tick result asm("x0");
    asm volatile("svc #0x1e" : "=r"(result) : : "memory");
    return result;
}

Scope::Scope(Point p) : point(p), start(svcGetSystemTick()) {}
Scope::~Scope() {
    auto elapsed = svcGetSystemTick() - start;
    __atomic_fetch_add(&samples[static_cast<unsigned>(point)].pending, elapsed, __ATOMIC_RELAXED);
}

// Only DrawMainHook flushes. Worker scopes count towards the draw in which they finish.
Frame::~Frame() {
    static unsigned frame;
    ++frame;
    for (unsigned i = 0; i < static_cast<unsigned>(Point::Count); ++i) {
        auto& sample = samples[i];
        Tick ticks = __atomic_exchange_n(&sample.pending, 0, __ATOMIC_RELAXED);
        sample.total += ticks;
        if (ticks > sample.peak)
            sample.peak = ticks;
        if (frame % 120 == 0 && sample.total) {
            char line[160];
            int len = std::snprintf(line, sizeof(line), "[LK] draw=%u %s ticks/frame avg=%llu max=%llu\n",
                                    frame, names[i], sample.total / 120, sample.peak);
            if (len > 0 && len < sizeof(line))
                hk::svc::OutputDebugString(line, len);
            sample.total = sample.peak = 0;
        }
    }
}
}
#endif
