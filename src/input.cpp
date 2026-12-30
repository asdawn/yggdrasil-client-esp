#include "game.h"
#include <algorithm>

namespace xm {
using nx::Packet;

const char *const Game::phrases[] = {"救命", "收到", "跟我上", "掩护我", "撤退", "再见"};

void Game::openChat() {
    if (!social) {
        note("此服未开放聊天");
        return;
    }
    chatFromMenu = screen == Menu;
    screen = QuickChat;
    cursor = 0;
    dirty = true;
}

void Game::sendChat() {
    Packet p;
    p.value(1, uint32_t(sequence) + 1);
    p.value(2, scene);
    p.small(3, 1); // Public chat. No destination or item link.
    p.wide(4, 0);
    p.text(6, phrases[cursor]);
    p.wide(7, 0);
    cursor = 0;
    screen = Field;
    send(0x5401, p);
}

const char *jobName(int id) {
    return id >= 1 && id <= starterCount ? starters[id - 1].name : "英灵";
}

const Game::Legend Game::legends[] = {
    {16, "拉丝媞雅拉"}, {25, "甘道夫"}, {32, "赵灵儿"}, {33, "柏拉图"}, {34, "南丁格尔"},
    {35, "史黛拉"}, {36, "罗宾汉"}, {37, "卡蒙斯"}, {38, "阿库娅"}, {39, "厄里斯"}};

bool Game::owned(int look) const {
    for (int i = 0; i < heroes; ++i)
        if (roster[i].look == look)
            return true;
    return false;
}

bool Game::secretKey(uint8_t edge) {
    static constexpr uint8_t code[] = {Up, Up, Down, Down, Left, Right, Left, Right, A, B, A, B};
    if (!edge)
        return false;
    if (edge != code[secretStep]) {
        // The last two ups may be the start of another attempt.
        secretStep = edge == Up ? (secretStep == 2 ? 2 : 1) : 0;
        return false;
    }
    if (edge == B)
        longB = true; // Eat this key's release as well.
    if (++secretStep == int(sizeof code)) {
        screen = LegendPick;
        legend = cursor = secretStep = 0;
        alias[0] = notice[0] = 0;
        return true;
    }
    // Keep normal directional selection, but never create during the ABAB suffix.
    return secretStep > 8;
}

void Game::intent(Packet &p) {
    p.value(1, scene);
    p.value(2, ++action);
}
void Game::stop(bool cancel) {
    target = 0;
    skill = false;
    picking = 0;
    nextRoute = now;
    if (walking && cancel && scene) {
        Packet p;
        intent(p);
        p.small(3, 4);
        p.small(4, 0);
        p.word(5, 0);
        p.word(6, 0);
        p.value(7, 0);
        send(0x5104, p);
    }
    walking = false;
}
void Game::move(Position to, int floor) {
    if (walking && !to.distance(goal) && floor == goalFloor)
        return;
    if (!to.distance(world.pos) && floor == world.floor)
        return;
    Tile t = tile(world, to);
    if (t == Wall || t == Person || t == House || t == Board || t == Tree || t == Pool ||
        t == Fountain) {
        stop();
        note("前方有阻挡");
        return;
    }
    Packet p;
    intent(p);
    p.small(3, 2);
    p.small(4, 0);
    p.word(5, to.x * 4 + 2);
    p.word(6, to.y * 4 + 2);
    p.value(7, 0);
    p.small(9, floor);
    goal = to;
    goalFloor = floor;
    walking = true;
    dirty = true;
    send(0x5104, p);
}
void Game::interact(int verb) {
    stop();
    Packet p;
    if (same(world.map, "royalia") && world.pos.distance({46, 34}) <= 2 && world.kills >= 10 &&
        world.fangs >= 5 && !(world.known & 2)) {
        p.value(1, scene);
        p.text(2, "hunt");
        p.wide(3, 1);
        p.value(5, 1);
        p.wide(6, 1);
        p.small(8, 2);
        p.value(9, 0);
        p.value(10, 0);
        send(0x5301, p);
        note("提交猎证");
        return;
    }
    intent(p);
    p.value(3, 0);
    p.small(4, verb == 1 && world.canEnter() ? 13 : verb);
    send(0x5109, p);
    note("交互中");
}

const Mob *Game::enemy() const {
    for (int i = 0; i < mobCount; i++)
        if (mobs[i].id == target)
            return &mobs[i];
    return nullptr;
}
void Game::startFight(bool cast) {
    if (!mobCount) {
        note("附近没有敌人");
        return;
    }
    int best = 0;
    for (int i = 1; i < mobCount; i++) {
        if (mobs[i].pos.distance(world.pos) < mobs[best].pos.distance(world.pos))
            best = i;
    }
    stop();
    target = mobs[best].id;
    skill = cast;
    note(cast ? "准备施放" : "追击中 B停止");
}

void Game::pursue() {
    if (picking) {
        for (int i = 0; i < dropCount; i++) {
            Drop &d = drops[i];
            if (d.id != picking)
                continue;
            if (world.pos.distance(d.pos) > 2) {
                if (!walking)
                    move(d.pos);
                return;
            }
            stop();
            Packet p;
            p.value(1, scene);
            p.text(2, "pick");
            p.wide(3, 1);
            p.wide(5, 1);
            p.value(7, 0);
            p.wide(8, d.id);
            p.wide(10, d.rev);
            send(0x5202, p);
            return;
        }
        stop();
    }
    const Mob *m = enemy();
    if (!m)
        return;
    int dx = m->pos.x - world.pos.x, dy = m->pos.y - world.pos.y;
    int reach = hero.job == 3 || (hero.job == 2 && skill) ? 6 :
                hero.job == 2 || hero.job == 4 ? 5 : 1;
    int x = world.pos.x % 192;
    bool safe = world.mazeFloor ? world.pos.distance({6, 6}) <= 2 :
                abs(world.pos.y - 32) <= 5 && (abs(x - 8) <= 5 || abs(x - 183) <= 5);
    if (safe || dx * dx + dy * dy > (reach == 1 ? 3 : reach * reach)) {
        if (due(now, nextRoute)) {
            move(m->pos);
            nextRoute = now + 400;
        }
        return;
    }
    if (walking) {
        bool cast = skill;
        stop();
        target = m->id;
        skill = cast;
    }
    if (!skill && !due(now, nextHit))
        return;
    Packet p;
    intent(p);
    p.value(3, 1);
    p.small(4, 1);
    p.small(5, 1);
    p.small(6, 0);
    p.value(7, skill ? hero.job * 100 + 1 : 0);
    p.small(8, 0);
    p.value(9, target);
    p.word(10, 0);
    p.word(11, 0);
    nextHit = now + 1050;
    if (skill) {
        target = 0;
        skill = false;
        note("施放技能");
    }
    send(0x5105, p);
}

static int group(int tpl) {
    if (tpl >= 2100001 && tpl <= 2100003)
        return 1;
    if (tpl >= 2100011 && tpl <= 2100013)
        return 2;
    return 0;
}
void Game::use(const Item &it) {
    Packet p;
    p.value(1, scene);
    if (it.box == 1 && group(it.tpl)) {
        p.text(2, "drink");
        p.wide(3, 1);
        p.wide(5, 1);
        p.small(7, group(it.tpl));
        p.wide(8, it.id);
        p.wide(10, it.rev);
        send(0x5106, p);
        note("使用药品");
        return;
    }
    bool dig = it.box == 1 && it.tpl == FieldChart;
    bool exchange = it.box == 1 && it.tpl == GoldCoin;
    if (dig || exchange) {
        if (dig && it.digRegion != world.mapID) {
            note("请先前往目标地图");
            return;
        }
        screen = Field;
        stop();
        Position site{it.digX, it.digY};
        if (dig && (world.pos.distance(site) || world.floor)) {
            move(site);
            note("到达后再次用图");
            return;
        }
    }
    const Goods *info = itemInfo(it.tpl);
    if (!dig && !exchange && it.box == 1 && (!info || info->slot != 1)) {
        note("无法装备");
        return;
    }
    p.text(2, "item");
    p.wide(3, 1);
    p.wide(5, 1);
    p.small(7, dig ? 16 : exchange ? 17 : it.box == 3 ? 10 : it.box == 1 ? 2 : 3);
    p.wide(8, it.id);
    p.wide(10, it.rev);
    p.value(12, 1);
    p.wide(13, it.box);
    p.value(15, it.slot);
    p.wide(16, 0);
    p.small(18, 0);
    p.wide(19, it.box == 1 ? 2 : 1);
    p.value(21, it.box == 1 ? 1 : 0);
    p.wide(22, 0);
    send(0x5201, p);
}

const char *Game::option(int i) const {
    switch (i) {
    case GateRoute:
        if (world.mazeFloor)
            return "离开迷宫";
        return town(world) ? "穿过北门" : "西口返回";
    case Inventory:
        return "行囊装备";
    case Shout:
        return "快捷喊话  B+A";
    case HealthPotion:
        return "喝生命药";
    case ManaPotion:
        return "喝法力药";
    case SecondRoute:
        if (world.temple)
            return world.noa ? "前往囚台" : "前往九头蛇";
        if (world.mazeFloor)
            return world.mazeState == 1 ? "前往下一层" : world.mazeState == 2 ? "挑战迷宫之主" : "前往首领";
        return town(world) ? (same(world.map, "royalia") ? "前往看板" : "前往王都") : "东口前进";
    case BridgeRoute:
        if (world.mazeFloor || world.gateCount)
            return world.mazeFloor ? "返回营地" : "迷宫入口";
        return world.hills ? (world.floor ? "前往桥下" : "前往桥面") : "前往出生点";
    case Nearby:
        return "附近交互";
    case ChooseHero:
        return "角色名册";
    default:
        return "断开连接";
    }
}
void Game::navigate(int choice) {
    if (choice == Shout) {
        openChat();
        return;
    }
    screen = Field;
    cursor = 0;
    switch (choice) {
    case GateRoute:
        if (world.mazeFloor) {
            interact(14);
            break;
        }
        move(town(world) ? Position{48, 57} : Position{3, 32});
        break;
    case Inventory:
        screen = Bag;
        break;
    case HealthPotion:
    case ManaPotion:
        for (int i = 0; i < world.count; i++) {
            const auto &it = world.items[i];
            if (it.box == 1 && group(it.tpl) == (choice == HealthPotion ? 1 : 2)) {
                use(it);
                return;
            }
        }
        note("没有这种药");
        break;
    case SecondRoute:
        if (world.temple && !world.noa)
            move({50, 34});
        else if (world.mazeFloor)
            move({58, 42});
        else if (town(world))
            move(same(world.map, "royalia") ? Position{46, 33} : Position{48, 3});
        else if (same(world.map, "wasteland"))
            note("已到最东端");
        else
            move({world.width - 4, 32});
        break;
    case BridgeRoute:
        if (world.mazeFloor)
            move({6, 6});
        else if (world.gateCount)
            move(world.nearestGate(world.pos));
        else if (world.hills)
            move({48, 46}, 1 - world.floor);
        else
            move(town(world) ? Position{48, 28} : Position{8, 32});
        break;
    case Nearby:
        interact();
        break;
    case ChooseHero:
        leave();
        break;
    case Disconnect:
        screen = Title;
        phase = Off;
        used = 0;
        break;
    }
}
void Game::playInput(uint8_t edge, uint8_t held, bool tapB) {
    int dx = bool(held & Right) - bool(held & Left), dy = bool(held & Up) - bool(held & Down);
    if (dx || dy) {
        if ((edge & 15) || due(now, repeat)) {
            Position dest{world.pos.x + dx, world.pos.y + dy};
            if (target || picking || (walking && goal.distance(dest)))
                stop();
            int level =
                tile(world, dest) == Bridge && (world.floor || tile(world, world.pos) == Ramp);
            move(dest, level);
            repeat = now + 120;
        }
    } else if (edge & A) {
        if (world.atNoa() && world.noa == 1 && hero.job != 90) {
            stop();
            screen = NoaConfirm;
        } else if (world.canEnter())
            interact();
        else if (dropCount) {
            stop();
            int best = 0;
            for (int i = 1; i < dropCount; i++)
                if (drops[i].pos.distance(world.pos) < drops[best].pos.distance(world.pos))
                    best = i;
            picking = drops[best].id;
        } else if (town(world))
            interact();
        else if (target)
            stop();
        else
            startFight(false);
    } else if (tapB) {
        if (walking || picking || target) {
            stop();
            note("已停止");
        } else
            startFight(true);
    }
    pursue();
}

void Game::tick(uint32_t ms, uint8_t keys) {
    if (chatText[0] && bulletinAt && (ms - bulletinAt) / 400 != (now - bulletinAt) / 400)
        dirty = true;
    now = ms;
    uint8_t edge = keys & ~previous;
    bool tapB = (previous & B) && !(keys & B) && !longB;
    if (edge & B) {
        bDown = now;
        longB = false;
    }
    previous = keys;
    if (edge || tapB)
        dirty = true;
    if (notice[0] && screen != Error && due(now, noteUntil)) {
        notice[0] = 0;
        dirty = true;
    }
    if (chatText[0] && due(now, chatUntil)) {
        chatText[0] = 0;
        dirty = true;
    }
    if (active()) {
        if (now - lastRx > 30000) {
            fail("连接超时");
            return;
        }
        if (phase == Online && now - lastPing >= 10000) {
            Packet ping;
            ping.value(1, now);
            send(2, ping);
            lastPing = now;
        }
    }
    if (screen == Field) {
        // Consume both the opening A press and the following B release.
        if ((keys & B) && !longB && (edge & A)) {
            longB = true;
            openChat();
            return;
        }
        if ((keys & B) && !longB && now - bDown >= 550) {
            stop();
            longB = true;
            cursor = 0;
            screen = Menu;
            notice[0] = 0;
            dirty = true;
            return;
        }
        playInput(edge, keys, tapB);
        return;
    }
    int d = bool(edge & (Right | Down)) - bool(edge & (Left | Up));
    auto spin = [&](int count) { cursor = (cursor + count + d) % count; };
    switch (screen) {
    case Title:
        if (!demo)
            spin(2);
        if (edge & A) {
            signup = demo ? !registered : cursor == 1;
            screen = Connecting;
            cursor = 0;
            notice[0] = 0;
        }
        break;
    case Roster:
        spin(std::min(8, heroes + 1));
        if (tapB) {
            screen = Title;
            phase = Off;
            cursor = 0;
        } else if (edge & A) {
            if (cursor == heroes) {
                screen = Create;
                cursor = 0;
            } else
                select(false);
        }
        break;
    case Take:
        if (tapB)
            screen = Roster;
        else if (edge & A)
            select(true);
        break;
    case Create:
        if (secretKey(edge))
            break;
        spin(starterCount);
        if (tapB) {
            secretStep = 0;
            screen = Roster;
            cursor = 0;
        } else if (edge & A)
            create();
        break;
    case LegendPick:
        spin(legendCount);
        if (tapB) {
            screen = Create;
            cursor = 0;
        } else if ((edge & A) && !owned(legends[cursor].look)) {
            legend = cursor;
            cursor = acceptName;
            alias[0] = 0;
            screen = LegendName;
        }
        break;
    case LegendName: {
        int n = int(strlen(alias));
        if (tapB) {
            if (n)
                alias[n - 1] = 0;
            else {
                screen = LegendPick;
                cursor = legend;
            }
        } else if (edge & A) {
            if (cursor == acceptName)
                create();
            else if (n < 16) {
                alias[n] = letters[cursor];
                alias[n + 1] = 0;
            }
        } else if (edge & (Up | Down)) {
            if (cursor == acceptName)
                cursor = edge & Down ? 0 : 27;
            else {
                cursor += edge & Down ? 9 : -9;
                if (cursor < 0 || cursor >= acceptName)
                    cursor = acceptName;
            }
        } else if (cursor != acceptName && d)
            cursor = cursor / 9 * 9 + (cursor % 9 + d + 9) % 9;
        break;
    }
    case NoaConfirm:
        if (tapB || !world.atNoa())
            screen = Field;
        else if ((edge & A) && world.noa == 1) {
            screen = Field;
            interact(15);
        }
        break;
    case Menu:
        spin(MenuCount);
        if (tapB)
            screen = Field;
        else if (edge & A)
            navigate(cursor);
        break;
    case QuickChat:
        spin(phraseCount);
        if (tapB) {
            screen = chatFromMenu ? Menu : Field;
            cursor = chatFromMenu ? Shout : 0;
        } else if (edge & A)
            sendChat();
        else if (!chatFromMenu)
            pursue();
        break;
    case Bag:
        spin(std::max(1, world.count));
        if (tapB) {
            cursor = Inventory;
            screen = Menu;
        } else if (edge & A && world.count)
            use(world.items[cursor]);
        break;
    case Error:
        if ((edge & A) || tapB) {
            screen = Title;
            notice[0] = 0;
            cursor = 0;
        }
        break;
    default:
        break;
    }
}
} // namespace xm
