#include "camera/ObserverSceneTraceSite.h"

#include <cassert>
#include <cstdint>
#include <vector>

int main() {
    using namespace ObserverSceneTraceSite;
    constexpr std::uint8_t id[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,
                                   0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    std::vector<std::uint8_t> text(0x511aec + 0x60);
    Site synthetic[siteCount];
    Target targets[siteCount];
    auto base = reinterpret_cast<std::uintptr_t>(text.data());
    for (std::size_t i=0; i<siteCount; ++i) {
        synthetic[i] = sites[i];
        synthetic[i].hash = ObserverDrawSite::hashBytes(text.data()+sites[i].offset, sites[i].size);
        targets[i] = {base + sites[i].offset + 0x100, base + sites[i].offset + 0x200};
    }
    auto check = [&](const std::uint8_t* bid, std::size_t size, bool ver, const std::uint8_t* bytes, std::size_t len) {
        return detail::check(bid, size, ver, bytes, len, targets, synthetic);
    };
    assert(check(id,sizeof(id),true,text.data(),text.size()) == Status::Ready);
    assert(check(nullptr,sizeof(id),true,text.data(),text.size()) == Status::MissingData);
    assert(check(id,4,true,text.data(),text.size()) == Status::UnsupportedBuild);
    assert(check(id,sizeof(id),false,text.data(),text.size()) == Status::UnsupportedBuild);
    assert(check(id,sizeof(id),true,text.data(),text.size()-1) == Status::TextTooSmall);
    for (const auto& site : synthetic) {
        text[site.offset] ^= 1;
        assert(check(id,sizeof(id),true,text.data(),text.size()) == Status::CodeMismatch);
        text[site.offset] ^= 1;
    }
    targets[0].hook = 0;
    assert(check(id,sizeof(id),true,text.data(),text.size()) == Status::BranchOutOfRange);
    targets[0].hook = base + sites[0].offset + 0x100;
    targets[2].trampoline = UINTPTR_MAX - 3;
    assert(check(id,sizeof(id),true,text.data(),text.size()) == Status::BranchOutOfRange);
    targets[2].trampoline = base + sites[2].offset + 0x9000000;
    assert(check(id,sizeof(id),true,text.data(),text.size()) == Status::BranchOutOfRange);
    std::vector<std::uint8_t> data(0x80);
    constexpr std::uintptr_t moduleBase = 0x10000000;
    const std::uintptr_t prepare = moduleBase + 0x511abc, deletion = moduleBase + 0x511aec;
    std::memcpy(data.data(), &prepare, sizeof(prepare));
    std::memcpy(data.data() + 0x40, &deletion, sizeof(deletion));
    assert(checkNerveDispatch(data.data(), data.size(), 0x1d97b18, moduleBase));
    assert(!checkNerveDispatch(data.data(), data.size(), 0x1d97b19, moduleBase));
    assert(!checkNerveDispatch(data.data(), 0x40, 0x1d97b18, moduleBase));
    data[0] ^= 1;
    assert(!checkNerveDispatch(data.data(), data.size(), 0x1d97b18, moduleBase));
}
