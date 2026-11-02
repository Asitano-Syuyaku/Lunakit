#include "camera/ObserverPhaseTraceSite.h"
#include <cassert>
#include <cstring>
#include <vector>

int main() {
    using namespace ObserverPhaseTraceSite;
    constexpr std::uint8_t id[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,
                                   0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    std::vector<std::uint8_t> text(0x847574 + 0x18), data(0x1238);
    Site synthetic[2] = {sites[0], sites[1]};
    Target targets[2];
    const auto base = reinterpret_cast<std::uintptr_t>(text.data());
    for (int i = 0; i < 2; ++i) {
        synthetic[i].hash = ObserverDrawSite::hashBytes(text.data()+sites[i].offset, sites[i].size);
        targets[i] = {base + sites[i].offset + 0x100, base + sites[i].offset + 0x200};
    }
    const auto camera = base + sites[0].offset, collision = base + sites[1].offset;
    std::memcpy(data.data(), &camera, sizeof(camera));
    std::memcpy(data.data()+0x1230, &collision, sizeof(collision));
    auto checkSites = [&] { return check(id,sizeof(id),true,text.data(),text.size(),data.data(),data.size(),0x1dd8218,targets,synthetic); };
    assert(checkSites() == Status::Ready);
    text[sites[0].offset] ^= 1;
    assert(checkSites() == Status::CodeMismatch);
    text[sites[0].offset] ^= 1;
    data[0x1230] ^= 1;
    assert(checkSites() == Status::DispatchMismatch);
    data[0x1230] ^= 1;
    targets[0].trampoline = base + sites[0].offset + 0x9000000;
    assert(checkSites() == Status::BranchOutOfRange);
}
