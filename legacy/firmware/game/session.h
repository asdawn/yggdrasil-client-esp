// game/session.h — 会话状态机：hello →(welcome)→ char_enter → 统一进场序列 → IN_WORLD。
// 消息处理只依赖 gen/messages_gen.h（protogen 单一事实源），未知消息/未知 tag 一律忽略。
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "core/entity_pool.h"
#include "core/frame_stream.h"
#include "gen/messages_gen.h"
#include "hal/hal.h"

namespace fw {

struct SelfStats {
  uint16_t level = 0, hp = 0, hp_max = 0, mp = 0, mp_max = 0;
  uint16_t atk_min = 0, atk_max = 0, def = 0, free = 0, skills = 0;
  uint32_t exp = 0, next_exp = 0, gold = 0;
  uint8_t stage = 0;
  uint16_t atk_ms = 0;    // P5 出手间隔（char_info/self_update；0=未下发）
  uint16_t as_rating = 0; // P5 攻速 rating
};

class Session {
 public:
  Hal* hal = nullptr;
  FrameStream fs;
  EntityPool pool;

  uint32_t self_eid = 0;
  int32_t self_xq = 0, self_yq = 0;  // 1/4 tile
  uint8_t self_dir = 8;
  SelfStats st;
  uint16_t map_id = 0;
  uint16_t map_w = 256, map_h = 256;
  std::string biome = "grass";
  bool entered = false;
  std::string token;  // welcome 后存下（骨架不接 SD 持久化，真机走 NVS）
  uint8_t auth_mode = 0;      // welcome.auth_mode：0=开发放行 1=账号表（掌机登录尚未接）
  uint16_t last_err = 0;      // 最近一次服务端错误码（GUI 状态行/调试用）
  std::string last_err_text;  // 对应文案

  // 验收计数
  int n_frames = 0, n_add = 0, n_del = 0, n_sync = 0, n_hit = 0, n_err = 0;
  // P5 世界层：Low tier 不建位图、不渲建筑体块（可走性权威在服务端 tryStep，掌机无本地
  // 裁决需求）。这里只按 map_info 哨兵对账收到的帧数，作为协议前向兼容的验收证据。
  int n_struct = 0, n_cell = 0;
  uint16_t exp_struct = 0, exp_cell = 0;
  uint16_t seq = 1;

  bool verbose = true;
  std::string enter_name;  // 非空=live 模式，welcome 后自动 char_enter
  uint8_t enter_cls = 1;
  bool sent_enter = false;

  void attach(Hal* h) { hal = h; }

  // 收一帧原始字节 → 切帧派发。返回本次派发的帧数。
  int step(const std::vector<uint8_t>& raw) {
    fs.feed(raw.data(), raw.size());
    const uint8_t* body;
    size_t blen;
    uint16_t msg, fseq;
    int n = 0;
    while (fs.nextView(body, blen, msg, fseq)) {
      n_frames++;
      dispatch(msg, body, blen);
      n++;
    }
    return n;
  }

  void dispatch(uint16_t msg, const uint8_t* p, size_t n) {
    switch (msg) {
      case MSG_WELCOME: {
        Welcome m;
        m.decode(p, n);
        token = m.token;
        auth_mode = m.auth_mode;
        if (verbose) printf("[fwsim] welcome sess=%u digest=%s\n", m.session, m.spec_digest.c_str());
        if (!enter_name.empty() && !sent_enter) {  // live：握手完成即建号/进场（回放包内已含）
          sent_enter = true;
          charEnter(enter_name, enter_cls);
        }
        break;
      }
      case MSG_ENTER_SCENE: {  // 统一进场序列清场检查点（与 PC 端同构）
        EnterScene m;
        m.decode(p, n);
        pool = EntityPool();
        n_struct = n_cell = exp_struct = exp_cell = 0;  // P5 世界层随图重建
        map_id = m.map_id;
        self_xq = m.x;
        self_yq = m.y;
        entered = true;
        if (verbose) printf("[fwsim] enter_scene map=%u at(%d,%d)q tick=%u\n", m.map_id, m.x, m.y, m.tick);
        break;
      }
      case MSG_MAP_INFO: {
        MapInfo m;
        m.decode(p, n);
        map_w = m.w;
        map_h = m.h;
        biome = m.biome;
        exp_struct = m.n_struct;  // P5 世界层哨兵（0=旧服务端，不校验）
        exp_cell = m.n_cell;
        n_struct = n_cell = 0;    // 每图重新对账（跳图会重发整层）
        break;
      }
      case MSG_MAP_STRUCT: {  // P5 建筑外观：收下即弃（Low tier 不渲染体块）
        MapStruct s;
        s.decode(p, n);
        n_struct++;
        if (verbose && n_struct == 1)
          printf("[fwsim] map_struct#1 id=%u kind=%u rect=(%u,%u)+%ux%u h=%u\n",
                 s.id, s.kind, s.x, s.y, s.w, s.h, s.height);
        break;
      }
      case MSG_MAP_CELLS: {  // P5 逐格阻挡 run：不建位图（8KB/图且无本地裁决），仅对账帧数
        MapCells c;
        c.decode(p, n);
        n_cell++;
        break;
      }
      case MSG_ENTITY_SELF: {
        EntitySelf m;
        m.decode(p, n);
        self_eid = m.eid;
        self_xq = m.x;
        self_yq = m.y;
        break;
      }
      case MSG_CHAR_INFO: {
        CharInfo m;
        m.decode(p, n);
        st.level = m.level; st.hp = m.hp; st.hp_max = m.hp_max; st.mp = m.mp; st.mp_max = m.mp_max;
        st.exp = m.exp; st.next_exp = m.next_exp; st.gold = m.gold; st.free = m.free;
        st.atk_min = m.atk_min; st.atk_max = m.atk_max; st.def = m.def; st.skills = m.skills;
        st.stage = m.stage;
        st.atk_ms = m.atk_ms; st.as_rating = m.as_rating;  // P5 攻速（真机 HUD 第 4 行备用）
        if (verbose) printf("[fwsim] char lv=%u hp=%u/%u atk=%u-%u def=%u stage=%u spd=%ums\n", st.level,
                            st.hp, st.hp_max, st.atk_min, st.atk_max, st.def, st.stage, st.atk_ms);
        break;
      }
      case MSG_SELF_UPDATE: {  // 增量：0=未变化（与 PC 端合并规则一致）
        SelfUpdate m;
        m.decode(p, n);
        if (m.hp) st.hp = m.hp;
        if (m.mp) st.mp = m.mp;
        if (m.level) st.level = m.level;
        if (m.exp) st.exp = m.exp;
        if (m.next_exp) st.next_exp = m.next_exp;
        if (m.free) st.free = m.free;
        if (m.gold) st.gold = m.gold;
        if (m.atk_ms) st.atk_ms = m.atk_ms;  // P5：装备/加点换档时跟随
        break;
      }
      case MSG_ENTITY_ADD: {
        EntityAdd m;
        m.decode(p, n);
        pool.upsert(m.eid, m.kind, m.x, m.y, m.dir, m.model, m.name);
        n_add++;
        break;
      }
      case MSG_ENTITY_DEL: {
        EntityDel m;
        m.decode(p, n);
        pool.del(m.eid);
        n_del++;
        break;
      }
      case MSG_ENTITY_SYNC: {
        EntitySync m;
        m.decode(p, n);
        if (m.eid == self_eid) {
          self_xq = m.x;
          self_yq = m.y;
          self_dir = m.dir;
        } else if (Ent* e = pool.find(m.eid)) {
          e->xq = m.x;
          e->yq = m.y;
          e->dir = m.dir;
        }
        n_sync++;
        break;
      }
      case MSG_DAMAGE_EVENT: {
        DamageEvent m;
        m.decode(p, n);
        n_hit++;
        if (verbose && n_hit <= 6)
          printf("[fwsim] hit %08x->%08x dmg=%u flags=%02x\n", m.src, m.dst, m.dmg, m.flags);
        break;
      }
      case MSG_ERROR: {
        Error m;
        m.decode(p, n);
        n_err++;
        last_err = m.code;
        last_err_text = m.message;
        if (verbose) printf("[fwsim] server error %u: %s\n", m.code, m.message.c_str());
        break;
      }
      default:  // pong/mob_hp/bag_*/npc_* 等：骨架仅前向兼容跳过
        break;
    }
  }

  // ---------- C2S ----------
  void send(uint16_t msg, const std::vector<uint8_t>& body) {
    std::vector<uint8_t> f;
    if (fw::appendFrame(f, msg, 0, seq++, body)) hal->sendFrame(f);
  }
  void hello(const std::string& cred) {
    Hello h;
    h.proto_ver = PROTO_VER;
    h.platform = 2;  // 2=掌机（0=PC 1=平板；真机 hello 同值，tier=2=Low）
    h.tier = 2;
    h.cred = cred;
    h.token = token;
    send(MSG_HELLO, h.encode_body());
  }
  void charEnter(const std::string& name, uint8_t cls) {
    CharEnter c;
    c.name = name;
    c.class_ = cls;
    send(MSG_CHAR_ENTER, c.encode_body());
  }
  void move(uint8_t dir) {
    MoveIntent mi;
    mi.dir = dir;
    mi.seq = seq;
    mi.t = hal->nowMs();
    send(MSG_MOVE_INTENT, mi.encode_body());
  }
  void act(uint8_t a, uint32_t target = 0) {
    Action ac;
    ac.act = a;
    ac.target = target;
    send(MSG_ACTION, ac.encode_body());
  }
  void ping() {
    Ping pg;
    pg.t = hal->nowMs();
    send(MSG_PING, pg.encode_body());
  }
};

}  // namespace fw
