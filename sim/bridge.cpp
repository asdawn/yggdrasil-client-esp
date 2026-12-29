// The host has a single device. The UI can read state for diagnostics, but
// gameplay is driven exclusively through keys and NextWire bytes.
#include "game.h"
#include <new>

namespace {
xm::Game game;
uint16_t frame[160 * 128];
} // namespace
extern "C" {
void xm_setup(const char *account, const char *pass, bool demo, uint32_t seed) {
    game.~Game();
    new (&game) xm::Game{};
    game.setup(account, pass, demo, seed);
}
void xm_tick(uint32_t ms, uint8_t keys) {
    game.tick(ms, keys);
}
void xm_connected() {
    game.connected();
}
void xm_fail() {
    game.fail("连接中断 请重试");
}
void xm_feed(const uint8_t *bytes, int size) {
    game.receive(bytes, size);
}
int xm_drain(uint8_t *out) {
    int n = game.used;
    memcpy(out, game.tx, n);
    game.used = 0;
    return n;
}
const uint16_t *xm_frame(bool force) {
    if (!force && !game.dirty)
        return nullptr;
    game.render(frame);
    game.dirty = false;
    return frame;
}
int xm_screen() {
    return game.screen;
}
const char *xm_map() {
    return game.world.map;
}
const char *xm_notice() {
    return game.notice;
}
const char *xm_chat() {
    return game.lastChat();
}
void xm_status(int64_t *out) {
    const auto &w = game.world;
    const int64_t values[] = {w.pos.x,       w.pos.y,        w.floor,    w.hp,
                              w.mp,          w.maxMp,        w.count,    w.items[0].box,
                              game.mobCount, game.dropCount, w.kills,    int64_t(w.coins),
                              game.hero.job, game.heroes,    game.cursor};
    memcpy(out, values, sizeof values);
}
}
