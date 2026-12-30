#include "game.h"
#include <cstdio>
#include <algorithm>

namespace xm {
using nx::Fields;
using nx::Packet;
// Required, combat, items, quest, mobs, formation (stable peer IDs),
// training, nearby drops and explicit loot receipts. No private encounters.
constexpr uint32_t caps = 0x7f | (1u << 16) | (1u << 21) | (1u << 25) | (1u << 26) | (1u << 27);
constexpr uint32_t socialCap = 1u << 8;

void Game::setup(const char *user, const char *pass, bool quick, uint32_t seed) {
    random = seed ? seed : 1;
    demo = quick;
    if (!user[0] || !pass[0] || strlen(user) >= sizeof account || strlen(pass) >= sizeof password) {
        fail("请先配置账号口令");
        return;
    }
    strcpy(account, user);
    strcpy(password, pass);
    secretStep = cursor = previous = 0;
    notice[0] = 0;
    longB = false;
    screen = Title;
    dirty = true;
}
void Game::connected() {
    filled = used = 0;
    sequence = 0;
    scene = 0;
    heroes = 0;
    created = 0;
    creatingLegend = false;
    lastRx = lastPing = now;
    assembling = leaving = false;
    phase = Hello;
    screen = Loading;
    dirty = true;
    Packet p;
    p.word(1, 2);
    send(1, p);
}
void Game::fail(const char *why) {
    phase = Off;
    screen = Error;
    used = 0;
    filled = 0;
    cursor = 0;
    stop(false);
    note(why);
}
void Game::note(const char *msg) {
    snprintf(notice, sizeof notice, "%s", msg);
    noteUntil = now + 1700;
    dirty = true;
}
void Game::send(int id, Packet &p) {
    if (!p.ok || used + p.n > int(sizeof tx)) {
        fail("发送队列已满");
        return;
    }
    p.finish(id, ++sequence);
    memcpy(tx + used, p.bytes, p.n);
    used += p.n;
}

void Game::receive(const uint8_t *data, int len) {
    while (len > 0 && active()) {
        int total = nx::Head;
        if (filled >= nx::Head)
            total += nx::le(frame + 5);
        int take = std::min(total - filled, len);
        memcpy(frame + filled, data, take);
        filled += take;
        data += take;
        len -= take;
        if (filled < nx::Head)
            continue;
        int body = nx::le(frame + 5);
        if (body > nx::MaxBody) {
            fail("数据帧过长");
            return;
        }
        if (filled == nx::Head + body) {
            Fields f;
            if (!f.parse(frame + nx::Head, body)) {
                fail("数据帧错误");
                return;
            }
            filled = 0;
            lastRx = now;
            dispatch(nx::le(frame), f);
        }
    }
}

void Game::list(int page) {
    Packet p;
    p.wide(2, 0);
    p.word(4, page);
    send(0x5002, p);
}
void Game::create() {
    char op[33], name[24];
    for (int i = 0; i < 4; i++) {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        snprintf(op + 8 * i, 9, "%08lx", (unsigned long)random);
    }
    snprintf(name, sizeof name, "行者%.6s", op);
    creatingLegend = screen == LegendName;
    const Starter &card = starters[creatingLegend ? 0 : cursor];
    Packet p;
    p.text(1, op);
    p.wide(2, 0);
    p.text(4, creatingLegend ? alias : name);
    p.small(5, creatingLegend ? 2 : 1);
    p.small(6, creatingLegend ? legends[legend].look : 0);
    p.value(7, creatingLegend ? 0 : card.body);
    p.small(8, creatingLegend ? 0 : card.sex);
    p.value(9, creatingLegend ? 0 : card.job);
    screen = Loading;
    send(0x5003, p);
}
void Game::select(bool takeover) {
    hero = roster[cursor];
    Packet p;
    p.wide(2, 0);
    p.wide(4, hero.id);
    p.small(6, takeover);
    screen = Loading;
    send(0x5004, p);
}
void Game::leave() {
    stop();
    leaving = true;
    Packet p;
    p.wide(3, hero.id);
    screen = Loading;
    send(0x5005, p);
}
void World::entity(const Fields &f) {
    uint64_t cid = f.wide(16);
    if (!cid)
        return;
    Peer *slot = nullptr;
    for (auto &p : peers) {
        if (p.id == cid) {
            slot = &p;
            break;
        }
        if (!p.id && !slot)
            slot = &p;
    }
    if (slot)
        *slot = {f.num(8) ? cid : 0,
                 {int(f.num(11) / 4), int(f.num(12) / 4)},
                 int(f.num(9)),
                 int(f.num(20))};
}

void Game::snapshot(int id, const Fields &f) {
    if (!scene || f.num(1) != scene || f.wide(3) != hero.id)
        return;
    if (id == 0x5088) {
        batch = f.num(5);
        pages = f.num(10);
        index = parts = 0;
        assembling = true;
        staging.count = 0;
        for (auto &p : staging.peers)
            p.id = 0;
        return;
    }
    if (!assembling && id == 0x508c) {
        world.entity(f);
        dirty = true;
        return;
    }
    if (!assembling || batch != f.num(5)) {
        fail("快照批次错误");
        return;
    }
    if (id == 0x5089) {
        if (parts != 7 || index != pages || int(f.num(8)) != pages) {
            fail("快照缺页");
            return;
        }
        assembling = false;
        bool arrival = !leaving && (screen == Loading || world.mapID != staging.mapID ||
                                    world.mazeFloor != staging.mazeFloor);
        if (arrival) {
            screen = Field;
            cursor = 0;
            chatText[0] = 0;
            mobCount = dropCount = 0;
            stop(false);
            note(town(staging) ? "长按B 打开菜单" : "按A 追击最近敌人");
        } else if (staging.pos.distance(world.pos) > 2) {
            stop(false);
            note("返回营地");
        } else if (staging.kills > world.kills)
            note("击杀成功 A拾取");
        else if (staging.hp < world.hp)
            note("受到攻击");
        if (staging.pos.distance(goal) == 0 && staging.floor == goalFloor)
            walking = false;
        if (staging.temple && staging.noa == 1 && !world.noa)
            note("获得祝福 前往囚台");
        if (staging.noa == 2 && world.noa != 2)
            note("已转为无职");
        world = staging;
        if (screen == Bag && cursor >= world.count)
            cursor = std::max(0, world.count - 1);
        dirty = true;
        return;
    }
    if (int(f.num(6)) != index++ || index > pages) {
        fail("快照页序错误");
        return;
    }
    auto &s = staging;
    switch (id) {
    case 0x508a: {
        char hash[65], elevation[65]{};
        f.text(7, s.map);
        f.text(19, hash);
        f.text(26, elevation);
        s.pos = {int(f.num(13) / 4), int(f.num(14) / 4)};
        s.width = f.num(17);
        s.floor = f.num(25);
        s.hills = elevation[0] != 0;
        s.mazeFloor = f.num(34);
        s.mazeDepth = f.num(35);
        s.mazeState = f.num(39);
        s.temple = s.mazeFloor && f.num(41) == 1;
        s.noa = f.num(42);
        s.gateCount = 0;
        int height;
        if (s.mazeFloor) {
            if (!same(s.map, "maze") || s.width != 64 || s.mazeFloor > s.mazeDepth ||
                s.mazeDepth > 10 || !f.text(37, s.mazeTitle) || !f.text(38, s.mask) ||
                strlen(s.mask) != 192) {
                fail("迷宫地图不符");
                return;
            }
            height = 48;
            s.mapID = MazeRegion;
        } else {
            s.mapID = terrainID(s.map, s.width, hash, elevation);
            height = terrainHeight(s.mapID);
            char list[256];
            if (f.text(33, list)) {
                for (const char *q = list; *q && s.gateCount < 32;) {
                    int x, y;
                    if (sscanf(q, "%d,%d", &x, &y) != 2 || x <= 0 || x >= s.width || y <= 0 || y >= height)
                        break;
                    s.gates[s.gateCount++] = {uint16_t(x), uint16_t(y)};
                    q = strchr(q, ';');
                    if (!q)
                        break;
                    ++q;
                }
            }
        }
        if (s.mapID < 0 || int(f.num(18)) != height || s.pos.x >= s.width || s.pos.y >= height) {
            fail("地图版本不符");
            return;
        }
        parts |= 1;
        break;
    }
    case 0x508b:
        if (f.wide(7) != hero.id) {
            fail("角色不符");
            return;
        }
        s.lv = f.num(11);
        s.xp = f.wide(13);
        s.need = f.wide(15);
        s.hp = f.num(17);
        s.maxHp = f.num(18);
        s.mp = f.num(19);
        s.maxMp = f.num(20);
        s.coins = f.wide(21);
        s.kills = f.num(30);
        s.fangs = f.num(31);
        s.known = f.num(32);
        parts |= 2;
        break;
    case 0x508c:
        s.entity(f);
        break;
    case 0x5281: {
        const auto box = f.wide(7);
        if (box >= 1 && box <= 3 && s.count < World::ItemCapacity) {
            char key[24];
            int region = f.text(26, key) ? chartRegion(key) : -1;
            s.items[s.count++] = {f.wide(11), f.wide(13), int(f.num(15)), int(f.num(17)),
                                  int(f.num(9)), int(box), uint16_t(f.num(27)),
                                  uint16_t(f.num(28)), int8_t(region)};
        }
        break;
    }
    case 0x5381:
        parts |= 4;
        break;
    }
}

// Rows contain decimal numbers and UTF-8 display names. Parse the 64-bit
// ground IDs without passing them through a float or a 32-bit long.
static bool row(const Fields &f, int tag, char *(&v)[10], int need, char (&buf)[256]) {
    if (!f.text(tag, buf))
        return false;
    v[0] = buf;
    int n = 1;
    for (char *p = buf; *p && n < 10; p++) {
        if (*p == ',') {
            *p = 0;
            v[n++] = p + 1;
        }
    }
    return n >= need;
}

void Game::dispatch(int id, const Fields &f) {
    if (id == 0x8001) {
        fail(f.num(1) == 1005 ? "账号已存在 请登录" : "账号或口令错误");
        return;
    }
    if (id == 0x8003 || id == 0x8005) {
        fail("请检查世界和版本");
        return;
    }
    if (phase != Online) {
        Packet p;
        if (phase == Hello && id == 0x81) {
            p.text(1, "next");
            p.word(2, 2);
            p.value(3, caps | socialCap | (1u << 28));
            phase = Offer;
            send(0x5001, p);
        } else if (phase == Offer && id == 0x5081 && f.num(2) == 2 && (f.num(4) & caps) == caps) {
            social = (f.num(4) & socialCap) != 0;
            p.text(1, account);
            p.text(2, password);
            phase = Auth;
            send(signup ? 3 : 4, p);
        } else if (phase == Auth && id == 0x83) {
            phase = Online;
            registered = true;
        } else
            fail("协议版本不符");
        return;
    }
    if (id == 0x82)
        return;
    dirty = true;
    if (id == 0x5085) {
        int code = f.num(3);
        if (screen == Loading) {
            if (scene && leaving) {
                leaving = false;
                screen = Field;
            } else if (scene) {
                fail("进入地图失败");
                return;
            } else if (creatingLegend && (code == 1001 || code == 1005)) {
                // Keep the chosen template and editable alias after a naming error.
                screen = LegendName;
                cursor = acceptName;
            } else if (code == 1007 && cursor < heroes) {
                screen = Take;
                return;
            } else {
                screen = Roster;
                cursor = 0;
            }
        }
        creatingLegend = false;
        stop(false);
        note(code == 1014   ? "无法到达"
             : code == 1001 ? "角色名无效"
             : code == 1005 ? "角色名已被使用"
             : code == 1017 ? "已在名册"
             : code == 1003 ? "请先退出副本"
             : code == 1016 ? "技能冷却或未开放"
             : code == 1020 ? "请先退出其他角色"
             : code == 1021 ? "装备已绑定"
                            : "操作未完成");
        return;
    }
    if (id == 0x5082) {
        int page = f.num(5);
        if (!page)
            heroes = 0;
        if (page != heroes || f.num(4) > 8 || page >= 8) {
            fail("名册页序错误");
            return;
        }
        if (f.num(6)) {
            Hero &h = roster[heroes++];
            h.id = f.wide(7);
            h.job = f.num(14);
            h.noa = f.num(23);
            h.look = f.num(11);
            h.body = f.num(12);
            h.lv = f.num(15);
            if (!h.id || !f.text(9, h.name)) {
                fail("名册错误");
                return;
            }
        }
        if (page + 1 < int(f.num(4))) {
            list(page + 1);
            return;
        }
        secretStep = 0;
        screen = heroes ? Roster : Create;
        cursor = 0;
        notice[0] = 0;
        for (int i = 0; i < heroes; i++)
            if (roster[i].id == created)
                cursor = i;
        if (created) {
            created = 0;
            select(false);
        }
        return;
    }
    if (id == 0x5084) {
        creatingLegend = false;
        if (f.num(4) != 1 || !f.wide(6)) {
            fail("创建未完成");
            return;
        }
        created = f.wide(6);
        list(0);
        return;
    }
    if (id == 0x5083) {
        stop(false);
        scene = action = 0;
        nextHit = now;
        assembling = leaving = false;
        screen = Loading;
        cursor = 0;
        if (f.num(2) == 3) {
            if (hero.id != f.wide(3) || !f.num(5)) {
                fail("角色不符");
                return;
            }
            scene = f.num(5);
            for (auto &r : rescues)
                r = {};
            Packet subscription;
            subscription.value(1, scene);
            subscription.small(2, 0);
            subscription.value(3, 0);
            send(0x5112, subscription);
        } else
            list(0);
        return;
    }
    if ((id >= 0x5088 && id <= 0x508c) || id == 0x5281 || id == 0x5381) {
        snapshot(id, f);
        return;
    }
    if (!scene || f.num(1) != scene)
        return;
    if (id == 0x5192) {
        for (int i = 0; i < 3; i++) {
            int tag = 4 + 6 * i;
            rescues[i] = {{int(f.num(tag + 1)), int(f.num(tag + 2))}, int(f.num(tag)), int(f.num(tag + 3)),
                          int(f.num(22 + i))};
        }
    } else if (id == 0x5483) {
        // Show the server's echo, not a speculative "sent" message.
        if (!social || f.num(2) != 1)
            return;
        if (f.wide(3) == 1) {
            char message[256]{};
            if (f.text(6, message))
                note(strstr(message, "速来截车") ? "公会召集 出城救人" : message);
            return;
        }
        if (f.wide(3) == hero.id)
            strcpy(chatName, "我");
        else if (!f.text(5, chatName))
            return;
        if (f.text(6, chatText)) {
            bulletinAt = f.wide(3) ? 0 : now;
            chatUntil = now + 3500;
            if (bulletinAt) {
                int chars = 0;
                for (const char *p = chatText; *p; ++p)
                    chars += (*p & 0xc0) != 0x80;
                chatUntil += std::max(0, chars - 10) * 400;
            }
        }
    } else if (id == 0x5189) {
        int n = f.num(4);
        if (n < 0 || n > 16) {
            fail("怪物列表过长");
            return;
        }
        for (int i = 0; i < n; i++) {
            char buf[256], *v[10]{};
            if (!row(f, i + 5, v, 10, buf)) {
                fail("怪物数据错误");
                return;
            }
            Mob &m = mobs[i];
            m.pos = {atoi(v[1]), atoi(v[2])};
            m.id = atoi(v[0]);
            m.hp = atoi(v[3]);
            m.maxHp = atoi(v[4]);
            m.wind = atoi(v[5]);
            m.lv = atoi(v[6]);
            snprintf(m.name, sizeof m.name, "%.31s", v[9]);
        }
        mobCount = n;
        if (target && !enemy())
            stop();
    } else if (id == 0x528b) {
        char key[24];
        if (!f.text(2, key) || !same(key, world.map))
            return;
        int n = f.num(3);
        if (n < 0 || n > 12) {
            fail("掉落列表过长");
            return;
        }
        for (int i = 0; i < n; i++) {
            char buf[256], *v[10]{};
            if (!row(f, 4 + i, v, 5, buf)) {
                fail("掉落数据错误");
                return;
            }
            drops[i] = {{atoi(v[3]), atoi(v[4])},
                        strtoull(v[0], nullptr, 10),
                        strtoull(v[1], nullptr, 10),
                        atoi(v[2]),
                        v[5] ? atoi(v[5]) : 0};
        }
        dropCount = n;
    } else if (id == 0x528c) {
        for (int i = 0; i < dropCount; i++)
            if (drops[i].id == f.wide(2)) {
                drops[i] = drops[--dropCount];
                break;
            }
        note(f.num(5) ? "拾取晶币" : f.num(6) == 3 ? "物品已入柜" : "物品已入包");
    } else if (id == 0x5186) {
        world.hp = f.num(11);
        if (f.num(8))
            note("未命中");
        else {
            char msg[48];
            snprintf(msg, sizeof msg, "%s -%lu", f.num(12) ? "暴击" : "命中",
                     (unsigned long)f.num(9));
            note(msg);
        }
    }
}
} // namespace xm
