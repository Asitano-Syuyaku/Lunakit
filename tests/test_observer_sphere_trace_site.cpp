#include "camera/ObserverSphereTraceSite.h"
#include <cassert>
#include <cstring>
#include <vector>

int main() {
    using namespace ObserverSphereTraceSite;
    constexpr std::uint8_t id[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,
                                   0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    std::vector<std::uint8_t> text(pushback + pushbackSize);
    std::memcpy(text.data() + call, &originalCall, sizeof(originalCall));
    auto callerDigest = ObserverDrawSite::hashBytes(text.data() + caller, callerSize);
    const auto calleeDigest = ObserverDrawSite::hashBytes(text.data() + callee, calleeSize);
    const auto pushbackDigest = ObserverDrawSite::hashBytes(text.data() + pushback, pushbackSize);
    const auto base = reinterpret_cast<std::uintptr_t>(text.data());
    auto checkSite = [&](std::uintptr_t target) {
        return check(id,sizeof(id),true,text.data(),text.size(),target,base + caller + 0x200,
                     base + caller + 0x300,callerDigest,calleeDigest,pushbackDigest);
    };
    assert(checkSite(base + call + 0x100) == Status::Ready);
    assert(checkSite(base + call + 0x9000000) == Status::BranchOutOfRange);
    assert(check(id,sizeof(id),true,text.data(),text.size(),base + call + 0x100,base + caller + 0x200,
                 base + caller + 0x9000000,callerDigest,calleeDigest,pushbackDigest) == Status::BranchOutOfRange);
    text[callee] ^= 1;
    assert(checkSite(base + call + 0x100) == Status::CodeMismatch);
    text[callee] ^= 1;
    text[pushback] ^= 1;
    assert(checkSite(base + call + 0x100) == Status::CodeMismatch);
    text[pushback] ^= 1;
    text[call] ^= 1;
    callerDigest = ObserverDrawSite::hashBytes(text.data() + caller, callerSize);
    assert(checkSite(base + call + 0x100) == Status::CodeMismatch);
}
