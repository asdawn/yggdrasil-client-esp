#include "game.h"
#include <cassert>
#include <string>
#include <cstring>

using namespace xm;
using nx::Packet;
int main() {
    Game game{};
    game.setup("locker", "temporary", false, 123);
    game.connected();
    auto receive = [&](int id, Packet p) {
        p.finish(id, 1);
        game.receive(p.bytes, p.n);
        assert(game.screen != Error);
    };
    receive(0x81, {});
    Packet offer;
    offer.word(2, 2);
    offer.value(4, 0xffffffff);
    receive(0x5081, offer);
    receive(0x83, {});
    game.hero.id = 7;
    Packet pres;
    pres.small(2, 3);
    pres.wide(3, 7);
    pres.value(5, 42);
    receive(0x5083, pres);
    game.used = 0;
    Packet base;
    base.value(1, 42);
    base.wide(3, 7);
    base.value(5, 8);
    Packet begin = base;
    const int pages = 48 + 11 + 96 + 48 + 3;
    begin.word(10, pages);
    receive(0x5088, begin);
    // One full snapshot includes both vaults. These are not usable on the device.
    int index = 0;
    auto page = [&](int id, Packet p) {
        p.word(6, index++);
        receive(id, p);
    };
    Packet scene = base;
    scene.text(7, "maze");
    scene.word(17, 64);
    scene.word(18, 48);
    scene.small(34, 1);
    scene.small(35, 2);
    scene.text(37, "test");
    scene.text(38, std::string(192, '.').c_str());
    page(0x508a, scene);
    Packet self = base;
    self.wide(7, 7);
    self.value(17, 180);
    page(0x508b, self);
    for (int box : {1, 2, 11, 12, 3}) {
        for (int i = 0; i < (box == 2 ? 11 : 48); i++) {
            Packet cell = base;
            cell.wide(7, box);
            cell.value(9, box == 3 ? 100000 + i : i);
            cell.wide(11, (1ULL << 42) + index);
            cell.wide(13, 11);
            cell.value(15, 1001002);
            cell.value(17, 1);
            page(0x5281, cell);
        }
    }
    page(0x5381, base);
    Packet end = base;
    end.word(8, pages);
    receive(0x5089, end);
    assert(game.world.count == 107);
    const auto &it = game.world.items[106];
    assert(it.box == 3 && it.slot == 100047);
    Packet picked;
    picked.value(1, 42);
    picked.small(6, 3);
    receive(0x528c, picked);
    assert(!strcmp(game.notice, "物品已入柜"));
    game.screen = Bag;
    game.cursor = 106;
    game.tick(1, A);
    game.tick(2, A);
    game.tick(3, 0);
    assert(game.used > nx::Head && nx::le(game.tx) == 0x5201);
    nx::Fields f;
    assert(f.parse(game.tx + nx::Head, game.used - nx::Head));
    assert(f.num(7) == 10 && f.wide(8) == it.id && f.wide(10) == it.rev && f.num(15) == 100047);
}
