// Host-only test. Exercise the same key edges, screens and wire encoding as the device.
#include "game.h"
#include <cassert>
#include <cstring>
#include <initializer_list>

using namespace xm;

static void press(Game &game, Key key) {
    static uint32_t ms = 1;
    game.tick(ms++, key);
    game.tick(ms++, key);
    game.tick(ms++, 0);
}

static void unlock(Game &game) {
    game.setup("tester", "temporary", true, 123);
    game.screen = Create;
    for (Key key : {Up, Up, Down, Down, Left, Right, Left, Right, A, B, A, B}) {
        press(game, key);
        assert(!game.used);
    }
    assert(game.screen == LegendPick);
}

// Decode the server's UTF-8 field and check the pixels of every name cell
// against a deliberately unsupported code point with the same advance.
static void checkName(const char *name, unsigned look) {
    Game game{};
    game.setup("tester", "temporary", false, 123);
    game.connected();
    auto receive = [&](int id, nx::Packet packet) {
        packet.finish(id, 1);
        game.receive(packet.bytes, packet.n);
        assert(game.screen != Error);
    };
    receive(0x81, {});
    nx::Packet offer;
    offer.word(2, 2);
    offer.value(4, 0xffffffff);
    receive(0x5081, offer);
    receive(0x83, {});
    nx::Packet page;
    page.small(4, 1);
    page.small(5, 0);
    page.small(6, 1);
    page.wide(7, 1);
    page.text(9, name);
    page.small(11, look);
    page.small(14, 90);
    page.small(15, 1);
    receive(0x5082, page);
    assert(game.screen == Roster && game.heroes == 1);
    assert(!strcmp(game.roster[0].name, name));
    uint16_t actual[160 * 128], fallback[160 * 128];
    game.render(actual);
    strcpy(game.roster[0].name, u8"\u0378\u0378\u0378\u0378\u0378\u0378");
    game.render(fallback);
    int x = 20;
    for (const char *p = name; *p; ++p) {
        if ((*p & 0xc0) == 0x80)
            continue;
        assert(x + 12 <= 94);
        int different = 0;
        for (int j = 34; j < 46; ++j)
            for (int i = x; i < x + 12; ++i)
                different += actual[j * 160 + i] != fallback[j * 160 + i];
        assert(different > 10);
        x += 12;
    }
}

int main() {
    const int looks[] = {16, 25, 32, 33, 34, 35, 36, 37, 38, 39};
    const char *names[] = {"拉丝媞雅拉", "甘道夫", "赵灵儿", "柏拉图", "南丁格尔",
                           "史黛拉", "罗宾汉", "卡蒙斯", "阿库娅", "厄里斯"};
    for (int i = 0; i < 10; ++i) {
        checkName(names[i], looks[i]);
        Game game{};
        unlock(game);
        for (int j = 0; j < i; ++j)
            press(game, Right);
        press(game, A);
        assert(game.screen == LegendName);
        if (i) {
            for (Key key : {Down, A, Right, A, B, A, Up})
                press(game, key);
        }
        press(game, A);
        assert(game.screen == Loading && game.used > nx::Head);
        nx::Fields f;
        assert(f.parse(game.tx + nx::Head, game.used - nx::Head));
        assert(f.num(5) == 2 && f.num(6) == unsigned(looks[i]));
        assert(!f.num(7) && !f.num(8) && !f.num(9));
        char name[17];
        assert(f.text(4, name) && !strcmp(name, i ? "AB" : ""));
    }
    Game game{};
    unlock(game);
    game.heroes = 1;
    game.roster[0].look = 16;
    press(game, A);
    assert(game.screen == LegendPick && !game.used);
    press(game, B);
    assert(game.screen == Create);
    press(game, A);
    nx::Fields f;
    assert(f.parse(game.tx + nx::Head, game.used - nx::Head));
    assert(f.num(5) == 1 && !f.num(6) && f.num(9) == 1);
}
