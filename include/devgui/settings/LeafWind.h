#pragma once

namespace LeafWind {
// LeafA's root is unique and survives a checkpoint reload at a different actor address.
struct Counts {
    struct Tree {
        float x, y, z;
        unsigned draws[6];
    } trees[32];
    unsigned size;
};
inline Counts counts;
void beginScene();
}  // namespace LeafWind
