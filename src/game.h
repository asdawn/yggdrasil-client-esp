#pragma once
#include "wire.h"
#include <cstdlib>

namespace xm {
enum Key : uint8_t { Up = 1, Down = 2, Left = 4, Right = 8, A = 16, B = 32 };
enum Screen {
    Title,
    Connecting,
    Loading,
    Roster,
    Create,
    Field,
    Menu,
    Bag,
    Error,
    Take,
    QuickChat,
    LegendPick,
    LegendName,
    NoaConfirm
};
enum Tile : uint8_t {
    Road,
    Wall,
    Tree,
    House,
    Fountain,
    Person,
    Board,
    Exit,
    Pool,
    Grass,
    Ramp,
    Bridge,
    Camp
};
struct Position {
    int x = 0, y = 0;
    int distance(Position p) const {
        int a = abs(x - p.x), b = abs(y - p.y);
        return a > b ? a : b;
    }
};
// The swordswoman shares the knight's wire job, but has a separate card.
struct Starter {
    uint8_t job, body, sex;
    const char *name;
};
inline constexpr Starter starters[] = {
    {1, 1, 1, "骑士"}, {2, 1, 1, "法师"}, {3, 3, 2, "弓手"},
    {4, 2, 2, "神官"}, {5, 1, 1, "刺客"}, {1, 2, 2, "剑士"},
};
constexpr int starterCount = sizeof(starters) / sizeof(starters[0]);
struct Hero {
    uint64_t id = 0;
    char name[65]{};
    int job = 0, lv = 0, look = 0, noa = 0, body = 0;
    int card() const { return job == 1 && body == 2 ? 6 : job; }
};
constexpr int MazeRegion = 99, FieldChart = 2000051, GoldCoin = 2000052;
int chartRegion(const char *key);
struct Item {
    uint64_t id, rev;
    int tpl, qty, slot, box;
    uint16_t digX, digY;
    int8_t digRegion;
};
struct Mob {
    Position pos;
    int id, hp, maxHp, wind, lv;
    char name[32];
};
struct Drop {
    Position pos;
    uint64_t id, rev;
    int tpl, coin;
};
struct Peer {
    uint64_t id;
    Position pos;
    int job, floor;
};
struct World {
    char map[24]{};
    int mapID = -1, width = 0, floor = 0;
    bool hills = false;
    int mazeFloor = 0, mazeDepth = 0, mazeState = 0;
    char mask[193]{}, mazeTitle[48]{};
    struct Entrance { uint16_t x, y; } gates[32]{};
    int gateCount = 0;
    Position nearestGate(Position p) const {
        Position best{};
        for (int i = 0; i < gateCount; ++i) {
            Position q{gates[i].x, gates[i].y};
            if (!i || p.distance(q) < p.distance(best))
                best = q;
        }
        return best;
    }
    bool temple = false;
    int noa = 0;
    bool atNoa() const { return temple && pos.distance({58, 42}) <= 1; }
    bool canEnter() const {
        if (mazeFloor)
            return (mazeState == 1 || mazeState == 2) && pos.distance({58, 42}) <= 1;
        return gateCount && pos.distance(nearestGate(pos)) <= 1;
    }
    Position pos;
    int hp = 0, maxHp = 0, mp = 0, maxMp = 0, lv = 0, kills = 0, known = 0, fangs = 0;
    uint64_t coins = 0, xp = 0, need = 0;
    static constexpr int ItemCapacity = 48 + 11 + 48; // Bag, equipment and one overflow page.
    Item items[ItemCapacity]{};
    Peer peers[12]{};
    int count = 0;
    void entity(const nx::Fields &f);
};

class Game {
  public:
    // The adapters own sockets, time and hardware. Only this class owns play state.
    void setup(const char *account, const char *pass, bool demo, uint32_t seed);
    void connected();
    void fail(const char *why);
    void receive(const uint8_t *bytes, int n);
    void tick(uint32_t ms, uint8_t keys);
    void render(uint16_t *pixels, const char *deviceHint = nullptr) const;
    uint8_t tx[2048];
    int used = 0;
    Screen screen = Title;
    World world;
    int cursor = 0, heroes = 0, dropCount = 0, mobCount = 0;
    Hero roster[8]{}, hero{};
    char notice[72]{};
    const char *lastChat() const { return chatText; }
    bool active() const { return screen != Title && screen != Error && screen != Connecting; }
    bool dirty = true;

  private:
    enum Phase { Off, Hello, Offer, Auth, Online } phase = Off;
    uint8_t frame[nx::Head + nx::MaxBody];
    int filled = 0;
    uint16_t sequence = 0;
    uint32_t scene = 0, action = 0, random = 0, now = 0, lastRx = 0, lastPing = 0;
    char account[17]{}, password[97]{};
    bool demo = false, signup = false, registered = false;
    uint64_t created = 0;
    World staging;
    uint32_t batch = 0;
    int pages = 0, index = 0;
    uint8_t parts = 0;
    bool assembling = false, leaving = false;
    struct Rescue {
        Position pos;
        int phase, guards, seconds;
    } rescues[3]{};
    Mob mobs[16]{};
    Drop drops[12]{};
    int target = 0;
    bool skill = false, walking = false;
    uint64_t picking = 0;
    Position goal;
    int goalFloor = 0;
    uint32_t nextHit = 0, nextRoute = 0, repeat = 0, bDown = 0, noteUntil = 0;
    uint8_t previous = 0;
    bool longB = false;
    enum MenuItem {
        GateRoute,
        Inventory,
        Shout,
        HealthPotion,
        ManaPotion,
        SecondRoute,
        BridgeRoute,
        Nearby,
        ChooseHero,
        Disconnect,
        MenuCount
    };
    static constexpr int phraseCount = 6;
    static const char *const phrases[phraseCount];
    bool social = false, chatFromMenu = false;
    char chatName[65]{}, chatText[256]{};
    uint32_t bulletinAt = 0;
    uint32_t chatUntil = 0;
    void openChat();
    void sendChat();
    void send(int id, nx::Packet &p);
    void dispatch(int id, const nx::Fields &f);
    void snapshot(int id, const nx::Fields &f);
    void list(int page);
    struct Legend {
        int look;
        const char *name;
    };
    static const Legend legends[10];
    static constexpr int legendCount = sizeof legends / sizeof legends[0];
    static constexpr char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    static constexpr int acceptName = sizeof letters - 1;
    int secretStep = 0, legend = 0;
    bool creatingLegend = false;
    char alias[17]{};
    bool secretKey(uint8_t edge);
    bool owned(int look) const;
    void create();
    void select(bool takeover);
    void leave();
    void playInput(uint8_t edge, uint8_t held, bool tapB);
    void intent(nx::Packet &p);
    void move(Position pos, int floor = 0);
    void stop(bool cancel = true);
    void interact(int verb = 1);
    void startFight(bool cast);
    void pursue();
    const Mob *enemy() const;
    void use(const Item &item);
    void note(const char *msg);
    void navigate(int choice);
    const char *option(int choice) const;
};

void renderPortal(uint16_t *pixels, const char *ssid, const char *key, const char *url,
                  const char *status, bool saved);
const char *jobName(int id);
struct Goods {
    int id;
    const char *name;
    int slot;
};
const Goods *itemInfo(int tpl);
const char *location(int id);
int terrainHeight(int id);
int terrainID(const char *key, int width, const char *hash, const char *elevation);
Tile tile(const World &w, Position p);
inline bool due(uint32_t now, uint32_t at) {
    return int32_t(now - at) >= 0;
}
inline bool same(const char *a, const char *b) {
    return strcmp(a, b) == 0;
}
inline bool town(const World &w) {
    return same(w.map, "royalia") || same(w.map, "arcana") || same(w.map, "sylvan");
}
} // namespace xm
