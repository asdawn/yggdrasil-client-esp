#include "game.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace xm {
namespace {
using Color = uint16_t;
constexpr Color rgb(unsigned n) {
    // Compensate for the XiaoMiao panel before RGB565 quantization. Adjust
    // palette entries only, never the framebuffer or antialiased pixels.
    int r = (n >> 16) & 255, g = (n >> 8) & 255, b = n & 255;
    int y = (77 * r + 150 * g + 29 * b) >> 8;
    auto channel = [y](int v) {
        return std::clamp(v + (v - y) / 5 + (y - 128) / 12, 0, 255);
    };
    return ((channel(r) >> 3) << 11) | ((channel(g) >> 2) << 5) | (channel(b) >> 3);
}
constexpr Color ink = rgb(0x101d34), navy = rgb(0x1c304b), blue = rgb(0x2c4a69),
                gold = rgb(0xffcd64), ice = rgb(0x8eddde), white = rgb(0xfff5de),
                fire = rgb(0xff6961), leaf = rgb(0x8dd45c);
struct Glyph {
    uint32_t code, rows[12];
};
#include "font.inc"

// Decode one code point. Unknown player names can contain characters outside
// the on-device font, so always advance by a whole code point.
unsigned decode(const char *&s) {
    unsigned c = uint8_t(*s++);
    if (c < 128)
        return c;
    int n = c >= 240 ? 3 : c >= 224 ? 2 : 1;
    c &= 63 >> n;
    while (n--) {
        if ((*s & 192) != 128)
            return '?';
        c = (c << 6) | (*s++ & 63);
    }
    return c;
}
int width(const char *s) {
    int n = 0;
    while (*s)
        n += decode(s) < 128 ? 6 : 12;
    return n;
}

struct Canvas {
    Color *pixels;
    void rect(int x, int y, int w, int h, Color c) {
        int end = std::min(160, x + w);
        x = std::max(0, x);
        if (x >= end)
            return;
        for (int j = std::max(0, y); j < std::min(128, y + h); j++)
            std::fill(pixels + j * 160 + x, pixels + j * 160 + end, c);
    }
    void text(int x, int y, const char *s, Color c, int scale = 1, int limit = 160) {
        while (*s) {
            unsigned code = decode(s);
            int w = code < 128 ? 6 : 12;
            if (x + w * scale > limit)
                return;
            auto end = glyphs + sizeof glyphs / sizeof *glyphs;
            auto g = std::lower_bound(glyphs, end, code,
                                      [](const Glyph &a, unsigned b) { return a.code < b; });
            if (g == end || g->code != code)
                g = &glyphs['?' - 32];
            for (int i = 0; i < 12; i++)
                for (int j = 0; j < w; j++)
                    if (unsigned a = (g->rows[i] >> (2 * j)) & 3) {
                        int px = x + j * scale, py = y + i * scale;
                        if (px < 0 || px >= 160 || py < 0 || py >= 128)
                            continue;
                        Color bg = pixels[160 * py + px];
                        auto blend = [&](unsigned mask) {
                            return (((bg & mask) * (3 - a) + (c & mask) * a) / 3) & mask;
                        };
                        rect(px, py, scale, scale, Color(blend(0xf800) | blend(0x7e0) | blend(31)));
                    }
            x += w * scale;
        }
    }
    void center(int y, const char *s, Color c = white, int scale = 1) {
        text(std::max(0, (160 - width(s) * scale) / 2), y, s, c, scale);
    }
    void bar(int x, int y, int w, int h, int value, int maximum, Color c) {
        rect(x, y, w, h, blue);
        if (maximum > 0)
            rect(x, y, int(int64_t(std::clamp(value, 0, maximum)) * w / maximum), h, c);
    }
    void backdrop() {
        for (int y = 0; y < 91; y++)
            rect(0, y, 160, 1, rgb(((14 + y / 2) << 16) | ((27 + y) << 8) | (57 + y)));
        for (int i = 1; i < 54; i++) {
            int x = i * 37 % 160, y = i * i * 7 % 47;
            rect(x, y, 1, 1, i % 4 ? ice : white);
            if (i % 13 == 0) {
                rect(x - 1, y, 3, 1, white);
                rect(x, y - 1, 1, 3, white);
            }
        }
        for (int i = -13; i <= 13; i++)
            for (int j = -13; j <= 13; j++)
                if (i * i + j * j <= 169)
                    rect(121 + i, 46 + j, 1, 1, j < 6 ? white : gold);
        for (int x = 0; x < 160; x++) {
            int y = 42 + abs((x + 12) % 47 - 23) + abs(x % 13 - 6);
            rect(x, y, 1, 92 - y, rgb(0x305675));
            y = 58 + abs((x + 35) % 64 - 32) / 2 + abs(x % 19 - 9) / 2;
            rect(x, y, 1, 94 - y, navy);
        }
        // Temple on the ridge
        for (int i = 0; i < 8; i++)
            rect(80 - i * 3, 43 + i, 1 + 6 * i, 1, ink);
        rect(55, 51, 51, 2, ink);
        rect(58, 54, 45, 1, ink);
        for (int x = 60; x <= 100; x += 8) {
            rect(x - 1, 55, 4, 18, ink);
            rect(x + 2, 55, 1, 18, blue);
            rect(x - 2, 55, 6, 2, ink);
            rect(x - 2, 71, 6, 2, ink);
        }
        for (int i = 0; i < 4; i++)
            rect(54 - i * 3, 73 + 2 * i, 53 + i * 6, 2, ink);
        for (int x = 0; x < 160; x++) {
            int y = 78 + abs(x - 80) / 7 + (x * 7 % 5);
            rect(x, y, 1, 128 - y, ink);
        }
        for (int x : {6, 19, 29, 126, 138, 151}) {
            for (int i = 0; i < 26; i++)
                rect(x - i / 5, 49 + x % 13 + i, 1 + 2 * (i / 5), 1, ink);
            rect(x - 1, 73, 3, 19, ink);
        }
    }
    void figure(int cx, int cy, int job, int scale = 1) {
        Color coat = job == 1 ? fire : job == 2 ? rgb(0xb698ff) : job == 3 ? leaf :
                     job == 4 ? ice : job == 5 ? rgb(0xeb657f) : job == 6 ? rgb(0x7cd0f5) : gold;
        auto r = [&](int x, int y, int w, int h, Color c) {
            rect(cx + x * scale, cy + y * scale, w * scale, h * scale, c);
        };
        r(-4, 4, 9, 2, ink);
        r(-4, -4, 8, 9, ink);
        r(-3, -5, 6, 10, ink);
        r(-3, -3, 6, 4, rgb(0xffc487));
        r(-2, -2, 1, 2, ink);
        r(1, -2, 1, 2, ink);
        r(-4, 1, 8, 3, coat);
        r(-2, 2, 4, 2, navy);
        r(0, 1, 1, 2, gold);
        r(-3, -4, 6, 1, white);
        if (job == 2) {
            r(-4, -4, 8, 1, coat);
            r(-2, -6, 5, 2, coat);
            r(0, -7, 2, 1, gold);
            r(4, -2, 1, 7, gold);
            r(3, -4, 3, 3, ice);
            r(4, -4, 1, 1, white);
        } else if (job == 4) {
            r(-3, -6, 6, 2, white);
            r(-1, -7, 2, 3, gold);
            r(4, -5, 1, 9, gold);
            r(3, -4, 3, 1, white);
        } else if (job == 5) {
            r(-3, -5, 6, 2, coat);
            r(-3, -1, 6, 2, navy);
            r(-5, -2, 1, 5, ice);
            r(4, -2, 1, 5, ice);
            r(-6, 2, 3, 1, gold);
            r(3, 2, 3, 1, gold);
        } else if (job == 3) {
            r(-3, -5, 6, 2, coat);
            r(-3, -6, 4, 1, coat);
            r(-4, -7, 2, 1, gold);
            r(4, -3, 1, 7, gold);
            r(5, -2, 1, 5, gold);
            r(6, -1, 1, 3, white);
        } else {
            r(-3, -5, 6, 2, ice);
            r(-2, -6, 4, 1, white);
            r(-1, -7, 4, 1, coat);
            r(-1, -6, 1, 4, gold);
            r(4, -3, 1, 6, white);
            r(3, 2, 3, 1, gold);
            r(-5, 1, 3, 4, gold);
            r(-4, 2, 1, 2, coat);
        }
    }
    void ground(Tile t, int x, int y, Position p, bool city, bool high) {
        unsigned noise = unsigned(p.x * 31 + p.y * 71 + p.x * p.y * 17);
        bool green = !city || t == Grass;
        if (green) {
            rect(x, y, 12, 12, noise % 3 ? rgb(0x639956) : rgb(0x6b9f58));
            int k = noise % 7, l = (noise >> 4) % 6;
            rect(x + 2 + k, y + l, 1, 2, leaf);
            rect(x + k, y + l + 1, 1, 1, leaf);
            rect(x + 8 - k, y + 9, 3, 1, noise % 13 ? rgb(0x488658) : gold);
        } else {
            rect(x, y, 12, 12, rgb(0xac9275));
            rect(x, y, 11, 11, noise % 4 ? rgb(0xd4b783) : rgb(0xcbae7d));
            rect(x + 1, y, 9, 1, rgb(0xe2c896));
            if (noise % 4 == 1)
                rect(x + 4, y + 7, 3, 1, rgb(0xb99d73));
        }
        switch (t) {
        case Wall:
            rect(x, y, 12, 12, navy);
            rect(x, y, 11, 8, blue);
            rect(x, y, 10, 2, rgb(0x668aa0));
            break;
        case Pool:
        case Fountain:
            rect(x, y, 12, 12, rgb(0x3379a3));
            rect(x + 2, y + 4 + noise % 4, 7, 1, ice);
            if (t == Fountain) {
                rect(x + 4, y, 4, 7, white);
                rect(x + 2, y + 1, 8, 2, ice);
            }
            break;
        case Tree:
            rect(x + 4, y + 6, 4, 6, navy);
            rect(x + 1, y + 1, 10, 8, rgb(0x1f4a44));
            rect(x + 2, y, 8, 7, rgb(0x24815d));
            rect(x + 3, y, 5, 3, leaf);
            break;
        case House:
            rect(x, y, 12, 12, rgb(0x824d40));
            rect(x + 1, y, 10, 9, rgb(0xc25b41));
            rect(x, y, 11, 2, rgb(0xfb9560));
            rect(x, y + 5, 12, 1, rgb(0x974539));
            break;
        case Board:
            rect(x + 5, y + 4, 2, 8, ink);
            rect(x + 1, y + 1, 10, 8, navy);
            rect(x + 2, y + 2, 8, 6, gold);
            rect(x + 3, y + 4, 5, 1, ink);
            rect(x + 3, y + 6, 3, 1, ink);
            break;
        case Exit:
            rect(x, y, 12, 12, blue);
            rect(x + 5, y + 3, 2, 7, gold);
            for (int i = 0; i < 4; i++)
                rect(x + 5 - i, y + 2 + i, 2 + i * 2, 1, gold);
            break;
        case Ramp:
        case Bridge:
            rect(x, y, 12, 12, t == Bridge && !high ? navy : rgb(0x845544));
            for (int i = 0; i < 12; i += 4)
                rect(x, y + i, 11, 3, t == Bridge && !high ? blue : rgb(0xc58b5d));
            break;
        case Person:
            figure(x + 6, y + 6, 0);
            break;
        default:
            break;
        }
    }
    void row(int y, bool selected) {
        rect(5, y, 149, 15, selected ? gold : navy);
        if (selected)
            text(8, y + 1, ">", ink);
    }
    void footer(const char *s, Color c = ice) {
        rect(0, 113, 160, 15, ink);
        center(115, s, c);
    }
};
} // namespace

void renderPortal(uint16_t *pixels, const char *ssid, const char *key, const char *url,
                  const char *status, bool saved) {
    Canvas c{pixels};
    c.rect(0, 0, 160, 128, ink);
    c.center(2, "小喵机配网", gold);
    c.center(18, status, white);
    if (saved) {
        c.center(58, "即将返回标题页", ice);
        c.center(79, "按 A 登录或注册");
        return;
    }
    c.rect(3, 33, 154, 51, navy);
    c.text(15, 35, "热点", ice);
    c.text(52, 35, ssid, white);
    c.center(48, "热点密码", ice);
    // Group digits only on the LCD. The actual hotspot key has no spaces.
    if (std::strlen(key) == 8) {
        char shown[10];
        std::snprintf(shown, sizeof shown, "%.4s %.4s", key, key + 4);
        c.center(59, shown, gold, 2);
    } else {
        c.center(59, key, gold, 2);
    }
    c.center(86, "手机浏览器打开", ice);
    c.center(99, url, white);
    c.footer("B 取消   5分钟后关闭");
}

void Game::render(uint16_t *pixels, const char *deviceHint) const {
    Canvas c{pixels};
    char buf[96];
    c.rect(0, 0, 160, 128, ink);
    if (screen == Title || screen == Connecting || screen == Loading || screen == Error) {
        c.backdrop();
        for (int layer = 1; layer >= 0; layer--)
            for (int i = 0; i < 4; i++)
                for (int y = 0; y < 24; y++)
                    for (int x = 0; x < 24; x++)
                        if (logo[i][y] & (1u << x))
                            c.rect(29 + i * 26 + x, 10 + y + layer * 2, 1, 1, layer ? ink : gold);
        if (screen == Title) {
            c.rect(22, 91, 116, 19, gold);
            c.center(94, demo ? "A  开始冒险" : cursor ? "A  注册账号" : "A  登录世界", ink);
            c.center(113, deviceHint ? deviceHint : demo ? "NEXT   /   小喵机" : "上下选择", ice);
        } else if (screen == Error) {
            c.center(91, notice, fire);
            c.center(110, deviceHint ? deviceHint : "A 返回", ice);
        } else
            c.center(97, screen == Connecting ? "正在连接..." : "正在同步...", gold);
        return;
    }
    if (screen == LegendPick) {
        snprintf(buf, sizeof buf, "隐藏人物   %d/%d", cursor + 1, legendCount);
        c.center(4, buf, gold);
        int first = std::clamp(cursor - 2, 0, legendCount - 5);
        for (int i = first; i < first + 5; ++i) {
            int y = 22 + 17 * (i - first);
            bool on = cursor == i;
            c.row(y, on);
            c.text(14, y + 1, legends[i].name, on ? ink : white);
            c.text(94, y + 1, owned(legends[i].look) ? "已在名册" :
                   legends[i].look >= 38 ? "神灵" : "英灵", on ? ink : ice);
        }
        c.footer("上下选择 A 取名 B 返回");
        return;
    }
    if (screen == LegendName) {
        c.center(1, legends[legend].name, gold);
        c.center(16, alias[0] ? alias : "使用原名", white);
        for (int i = 0; i < acceptName; ++i) {
            int x = 5 + 17 * (i % 9), y = 32 + 15 * (i / 9);
            c.rect(x, y, 15, 14, i == cursor ? gold : navy);
            char glyph[] = {letters[i], 0};
            c.text(x + 5, y + 1, glyph, i == cursor ? ink : ice);
        }
        c.rect(5, 94, 151, 15, cursor == acceptName ? gold : blue);
        c.center(95, "确认创建", cursor == acceptName ? ink : white);
        c.footer(notice[0] ? notice : "A 选择  B 删除或返回");
        return;
    }
    if (screen == Create || screen == Take) {
        const int firstCard = cursor / 3 * 3;
        c.center(9, screen == Take ? "角色正在游戏中" :
                    firstCard == 0 ? "选择职业 1/2" : "选择职业 2/2", gold);
        for (int i = 0; i < 3 && screen == Create; i++) {
            int x = i * 51 + 5;
            const int index = firstCard + i;
            bool on = index == cursor;
            c.rect(x, 31, 48, 66, on ? gold : blue);
            c.rect(x + 1, 32, 46, 49, navy);
            c.figure(x + 23, 58, index + 1, 3);
            c.text(x + 12, 83, jobName(index + 1), on ? ink : white);
        }
        if (screen == Take) {
            c.center(49, hero.name);
            c.center(76, "接管将断开原连接", fire);
        }
        c.footer(screen == Take ? "A 接管   B 取消" : "左右选择 A 创建 B 返回");
        return;
    }
    if (screen == NoaConfirm) {
        c.center(5, "Noa Titan 的祝福", gold);
        c.center(23, "永久转为无职？", white);
        c.center(39, "保留等级加点和招式", ice);
        c.center(55, "可用五职武器", ice);
        c.center(71, "四项每级加一 无专长", ice);
        c.center(87, "经验熟练度为一成", gold);
        c.footer("A 确认   B 保留祝福");
        return;
    }
    if (screen == QuickChat) {
        c.center(2, "快捷喊话  /  全服", gold);
        for (int i = 0; i < phraseCount; ++i) {
            int y = 17 + 16 * i;
            bool on = i == cursor;
            c.row(y, on);
            snprintf(buf, sizeof buf, "%d", i + 1);
            c.text(21, y + 1, buf, on ? ink : ice);
            c.center(y + 1, phrases[i], on ? ink : white);
        }
        c.footer("上下选择 A发送 B取消");
        return;
    }
    if (screen == Field) {
        auto sx = [&](int x) { return 80 + (x - world.pos.x) * 12; };
        auto sy = [&](int y) { return 64 - (y - world.pos.y) * 12; };
        bool city = town(world);
        for (int j = 4; j >= -4; j--)
            for (int i = -7; i <= 7; i++) {
                Position p{world.pos.x + i, world.pos.y + j};
                c.ground(tile(world, p), sx(p.x) - 6, sy(p.y) - 6, p, city, world.floor);
            }
        for (const auto &p : world.peers)
            if (p.id && p.id != hero.id && p.floor == world.floor)
                c.figure(sx(p.pos.x), sy(p.pos.y), p.job);
        const char *fields[] = {"grassland", "greenmarch", "shadowmoor"};
        const char *towns[] = {"royalia", "sylvan", "arcana"};
        const char *captives[] = {"女骑士", "精灵", "女法师"};
        const int jobs[] = {1, 3, 2};
        int wagon = -1;
        for (int i = 0; i < 3; i++) {
            auto &r = rescues[i];
            int x = sx(r.pos.x), y = sy(r.pos.y);
            if (same(world.map, fields[i]) && (r.phase == 1 || r.phase == 2 || r.phase == 5)) {
                wagon = i;
                if (r.phase == 5) {
                    c.rect(x - 8, y - 8, 17, 1, fire);
                    c.rect(x - 8, y + 8, 17, 1, fire);
                    c.rect(x - 8, y - 8, 1, 17, fire);
                    c.rect(x + 8, y - 8, 1, 17, fire);
                }
                c.figure(x, y, jobs[i]);
                for (int dx : {-5, -2, 2, 5})
                    c.rect(x + dx, y - 6, 1, 12, ice);
                c.rect(x - 5, y - 6, 11, 1, gold);
                c.rect(x - 5, y + 4, 11, 2, gold);
            } else if (same(world.map, towns[i]) && r.phase == 3) {
                c.figure(x, y, jobs[i]);
            }
        }
        for (int i = 0; i < mobCount; i++) {
            const Mob &m = mobs[i];
            int x = sx(m.pos.x), y = sy(m.pos.y);
            Color fur = m.wind ? fire : rgb(0xa84e65);
            c.rect(x - 5, y - 3, 10, 8, ink);
            c.rect(x - 4, y - 2, 8, 5, fur);
            for (int d : {-4, 2}) {
                c.rect(x + d, y - 5, 2, 4, fur);
                c.rect(x + d / 2, y, 1, 2, white);
            }
            c.bar(x - 5, y - 7, 10, 1, m.hp, m.maxHp, target == m.id ? gold : fire);
        }
        for (int i = 0; i < dropCount; i++) {
            int x = sx(drops[i].pos.x), y = sy(drops[i].pos.y);
            c.rect(x - 4, y - 6, 8, 8, ink);
            c.rect(x - 3, y - 5, 6, 6, drops[i].coin ? gold : ice);
            c.rect(x - 2, y - 4, 2, 3, white);
        }
        c.figure(80, 64, hero.card());
        c.rect(77, 53, 6, 1, ink);
        c.rect(78, 54, 4, 1, ink);
        c.rect(79, 55, 2, 1, ink);
        c.rect(78, 53, 4, 1, gold);
        c.rect(79, 54, 2, 1, gold);
        c.rect(0, 0, 160, 15, ink);
        if (world.temple) {
            c.text(3, 1, "锁潮神殿", gold);
        } else if (world.mazeFloor) {
            snprintf(buf, sizeof buf, "%.6s %d/%d", world.mazeTitle, world.mazeFloor, world.mazeDepth);
            c.text(3, 1, buf, gold, 1, 78);
        } else
            c.text(3, 1, location(world.mapID), gold);
        snprintf(buf, sizeof buf, "L%d", world.lv);
        c.text(78, 1, buf, white);
        c.bar(105, 3, 51, 4, world.hp, world.maxHp, fire);
        c.bar(105, 9, 51, 3, world.mp, world.maxMp, ice);
        if (dropCount) {
            snprintf(buf, sizeof buf, "A 拾取 x%d", dropCount);
            c.rect(2, 17, 64, 15, ink);
            c.text(5, 18, buf, gold);
        } else if (const Mob *m = enemy()) {
            c.rect(2, 17, 85, 18, ink);
            c.text(5, 18, m->name, white, 1, 85);
            c.bar(5, 31, 79, 2, m->hp, m->maxHp, fire);
        }
        if (wagon >= 0) {
            auto &r = rescues[wagon];
            if (r.phase == 5)
                snprintf(buf, sizeof buf, "传送阵 %d,%d %d:%02d 剩%d", r.pos.x, r.pos.y,
                         r.seconds / 60, r.seconds % 60, r.guards);
            else
                snprintf(buf, sizeof buf, "%s %d,%d %s%d", captives[wagon], r.pos.x, r.pos.y,
                         r.phase == 1 ? "移动" : "截停", r.guards);
            c.rect(2, 96, 154, 14, ink);
            c.text(4, 97, buf, r.phase == 5 ? gold : ice);
        }
        if (chatText[0]) {
            c.rect(3, 81, 154, 30, ink);
            c.rect(3, 81, 2, 30, ice);
            c.text(9, 83, chatName, ice, 1, 155);
            const char *line = chatText;
            if (bulletinAt) {
                int skip = int((now - bulletinAt) / 400) - 3;
                int pixels = width(line);
                while (*line && pixels > 144 && skip-- > 0)
                    pixels -= decode(line) < 128 ? 6 : 12;
            }
            c.text(9, 97, line, white, 1, 155);
        }
        if (notice[0])
            c.footer(notice, gold);
        else {
            const char *hint = world.atNoa() && world.noa == 1 && hero.job != 90 ? "A转职"
                               : world.canEnter() ? (world.mazeState == 2 ? "A挑战" : "A进入")
                               : dropCount           ? "A拾取"
                               : walking || target ? "B停止"
                               : city              ? "A交互"
                                                   : "A追击 B技能";
            snprintf(buf, sizeof buf, "%s%s %d,%d%s", hint, city && !walking ? " 长B菜单" : "",
                     world.pos.x, world.pos.y, world.floor ? " +" : "");
            c.footer(buf);
        }
        return;
    }
    int n = screen == Roster ? std::min(8, heroes + 1) : screen == Bag ? world.count : MenuCount;
    int first = std::clamp(cursor - 2, 0, std::max(0, n - 5));
    if (screen == Menu) {
        snprintf(buf, sizeof buf, "%s L%d   晶币 %llu", world.noa == 2 ? "无职" : hero.look >= 38 ? "神灵" : jobName(hero.card()), world.lv,
                 (unsigned long long)world.coins);
        c.center(1, buf, gold);
        snprintf(buf, sizeof buf, "HP %d/%d  MP %d/%d", world.hp, world.maxHp, world.mp,
                 world.maxMp);
        c.center(15, buf);
        c.bar(6, 29, 148, 2, int(world.xp), int(world.need), ice);
    } else {
        snprintf(buf, sizeof buf, "%s    %d/%d", screen == Roster ? "角色名册" : "行囊装备",
                 n ? cursor + 1 : 0, n);
        c.center(10, buf, gold);
        if (!n)
            c.center(60, "行囊空空");
    }
    for (int i = first; i < std::min(n, first + 5); i++) {
        int y = 33 + 16 * (i - first);
        bool on = i == cursor;
        c.row(y, on);
        Color fg = on ? ink : white;
        if (screen == Menu)
            c.text(20, y + 1, option(i), fg);
        else if (screen == Roster) {
            if (i == heroes)
                c.text(20, y + 1, "+ 新角色", fg);
            else {
                c.text(20, y + 1, roster[i].name, fg, 1, 94);
                snprintf(buf, sizeof buf, "%s L%d", roster[i].noa == 2 ? "无职" : roster[i].look >= 38 ? "神灵" : jobName(roster[i].card()), roster[i].lv);
                c.text(95, y + 1, buf, fg);
            }
        } else {
            const Item &it = world.items[i];
            const Goods *g = itemInfo(it.tpl);
            if (it.tpl == FieldChart)
                snprintf(buf, sizeof buf, "图 %s", location(it.digRegion));
            else if (g && g->id != it.tpl)
                snprintf(buf, sizeof buf, "%s %d", g->name, it.tpl - g->id);
            else if (g)
                snprintf(buf, sizeof buf, "%s", g->name);
            else
                snprintf(buf, sizeof buf, "#%d", it.tpl);
            c.text(17, y + 1, it.box == 1 ? "包" : it.box == 2 ? "装" : "柜", on ? ink : ice);
            c.text(34, y + 1, buf, fg, 1, 122);
            snprintf(buf, sizeof buf, "x%d", it.qty);
            c.text(123, y + 1, buf, fg);
        }
    }
    if (n > 5)
        c.rect(156, 33 + 80 * first / n, 2, 80 * 5 / n, ice);
    if (screen == Bag && n && !notice[0] && world.items[cursor].box == 1) {
        const Item &it = world.items[cursor];
        if (it.tpl == FieldChart) {
            snprintf(buf, sizeof buf, "A 寻宝 %d,%d", it.digX, it.digY);
            c.footer(buf, gold);
            return;
        }
        if (it.tpl == GoldCoin) {
            c.footer("A 兑换 1000 AQUA", gold);
            return;
        }
    }
    c.footer(notice[0] ? notice : screen == Bag ? "A 用药装卸取柜 B 返回" : "A 确认   B 返回");
}
} // namespace xm
