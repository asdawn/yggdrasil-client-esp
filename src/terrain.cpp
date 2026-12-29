#include "game.h"

namespace xm {
namespace {
struct Region {
    const char *key, *name;
    int width, height, first;
    const char *digest;
};
struct Patch {
    int x0, y0, x1, y1;
    Tile type;
};
#include "maps.inc"
} // namespace

const Goods *itemInfo(int tpl) {
    for (const Goods &g : goods)
        if (g.id == tpl || (g.id % 1000 == 0 && tpl > g.id && tpl <= g.id + 200))
            return &g;
    return nullptr;
}

int chartRegion(const char *key) {
    for (unsigned i = 0; i < sizeof regions / sizeof regions[0]; i++)
        if (same(key, regions[i].key))
            return int(i);
    return -1;
}

const char *location(int id) {
    if (id == MazeRegion)
        return "迷宫";
    return id < 0 ? "未知" : regions[id].name;
}
int terrainHeight(int id) {
    return id < 0 ? 0 : id == MazeRegion ? 48 : regions[id].height;
}
int terrainID(const char *key, int width, const char *hash, const char *elevation) {
    if (*elevation && !same(elevation, hillsHash) && !same(elevation, hillsHashCRLF))
        return -1;
    for (unsigned i = 0; i < sizeof regions / sizeof regions[0]; i++) {
        const Region &r = regions[i];
        if (same(key, r.key) && r.width == width && same(hash, r.digest))
            return i;
    }
    return -1;
}

Tile tile(const World &w, Position p) {
    if (w.mapID < 0 || p.x < 0 || p.y < 0 || p.x >= w.width || p.y >= terrainHeight(w.mapID))
        return Wall;
    if (w.mapID == MazeRegion) {
        if (p.y >= 48 || p.x >= 64 || w.mask[p.y / 4 * 16 + p.x / 4] == '#')
            return Wall;
        if (w.temple && !p.distance({58, 42}))
            return Person;
        if ((w.mazeState == 1 || w.mazeState == 2) && !p.distance({58, 42}))
            return Exit;
        return p.distance({6, 6}) <= 2 ? Camp : Road;
    }
    if (w.gateCount && !p.distance(w.nearestGate(p)))
        return Exit;
    int row = regions[w.mapID].first + p.y;
    for (int i = starts[row]; i < starts[row + 1]; i++) {
        if (p.x >= (runs[i] & 1023))
            continue;
        Tile t = Tile(runs[i] >> 10);
        if (w.hills && t == Road) {
            for (const Patch &a : patches)
                if (p.x >= a.x0 && p.y >= a.y0 && p.x < a.x1 && p.y < a.y1)
                    return a.type;
        }
        return t;
    }
    return Wall;
}
} // namespace xm
