#include "camera/ObserverArrowScratch.h"

#include <cassert>
#include <cstdint>
#include <thread>

int main() {
    int privateHolder = 0, otherHolder = 0;
    ObserverArrowScratch scratch(&privateHolder);
    {
        ObserverArrowScratch::Access wrong(scratch, &otherHolder);
        assert(!wrong);
        ObserverArrowScratch::Access access(scratch, &privateHolder);
        assert(access);
        {
            ObserverArrowScratch::Access::Part part(access, &privateHolder, 511, 512);
            assert(part && part.ring());
            auto* ring = part.ring();
            assert(ring->entries && ring->capacity == 512 && ring->start == 0 && ring->count == 0);
            ring->entries[0].header = 0x1234;
            ring->entries[0].prism = 0x5678;
            ring->count = 1;
        }
        ObserverArrowScratch::Access nested(scratch, &privateHolder);
        assert(!nested);
        std::thread other([&] {
            ObserverArrowScratch::Access overlapping(scratch, &privateHolder);
            assert(!overlapping);
        });
        other.join();
        ObserverArrowScratch::Access::Part full(access, &privateHolder, 512, 512);
        assert(!full && !full.ring() && !access);
        ObserverArrowScratch::Access::Part stillFailed(access, &privateHolder, 0, 512);
        assert(!stillFailed);
    }
    {
        ObserverArrowScratch::Access access(scratch, &privateHolder);
        ObserverArrowScratch::Access::Part part(access, &privateHolder, 0, 512);
        assert(part && part.ring()->entries[0].header == 0 && part.ring()->entries[0].prism == 0);
        assert(part.ring()->count == 0 && part.ring()->start == 0);
        ObserverArrowScratch::Access::Part recursive(access, &privateHolder, 0, 512);
        assert(!recursive && !access);
    }
    {
        ObserverArrowScratch::Access access(scratch, &privateHolder);
        ObserverArrowScratch::Access::Part wrong(access, &otherHolder, 0, 512);
        assert(!wrong && !access);
    }
    {
        ObserverArrowScratch::Access access(scratch, &privateHolder);
        ObserverArrowScratch::Access::Part wrongCapacity(access, &privateHolder, 0, 511);
        assert(!wrongCapacity && !access);
    }
    {
        ObserverArrowScratch::Access access(scratch, &privateHolder);
        ObserverArrowScratch::Access::Part invalidCount(access, &privateHolder, UINT32_MAX, 512);
        assert(!invalidCount && !access);
    }
    {
        ObserverArrowScratch second(&otherHolder);
        ObserverArrowScratch::Access firstAccess(scratch, &privateHolder);
        ObserverArrowScratch::Access secondAccess(second, &otherHolder);
        ObserverArrowScratch::Access::Part first(firstAccess, &privateHolder, 0, 512);
        ObserverArrowScratch::Access::Part other(secondAccess, &otherHolder, 0, 512);
        assert(first && other && first.ring() != other.ring());
        assert(first.ring()->entries != other.ring()->entries);
    }
    ObserverArrowScratch unbound(nullptr);
    ObserverArrowScratch::Access missing(unbound, nullptr);
    assert(!missing);
}
