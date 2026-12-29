// game/scene.h — Low 档 10×8 视口渲染（占位色块版；A 线切片落地后换 4bit 图集）。
// 世界坐标：tile 浮点×4 量化；北=y+，屏幕 y 向下，与 PC 端同规则取 -y。
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/drawbuf.h"
#include "game/session.h"

namespace fw {

inline int st_bar(uint32_t v, uint32_t max, int full) {
  if (!max) return 0;
  int w = int(uint64_t(v) * uint64_t(full) / uint64_t(max));
  return w > full ? full : (w < 0 ? 0 : w);
}

inline uint16_t biomeColor(const std::string& biome, int tx, int ty) {
  uint32_t h = uint32_t(tx * 73856093) ^ uint32_t(ty * 19349663);
  int v = int(h % 3);  // 三档抖动（hash 草斑，同 PC M0 思路）
  if (biome == "forest") return rgb565(18 + v * 6, 74 + v * 10, 26 + v * 4);
  if (biome == "cave" || biome == "desolate") return rgb565(40 + v * 6, 36 + v * 5, 48 + v * 8);
  if (biome == "snow" || biome == "ice") return rgb565(150 + v * 8, 168 + v * 8, 190 + v * 6);
  if (biome == "town" || biome == "city") return rgb565(72 + v * 5, 66 + v * 5, 58 + v * 5);
  return rgb565(34 + v * 6, 96 + v * 12, 34 + v * 6);  // grass
}

inline void drawTile(DrawBuf& d, int sx, int sy, uint16_t c) { d.fillRect(sx, sy, TILE, TILE, c); }

inline void drawScene(DrawBuf& d, Session& s) {
  d.fillAll(rgb565(0, 0, 0));
  // 相机：自身居中（tile 浮点）
  float camx = s.self_xq / 4.0f, camy = s.self_yq / 4.0f;
  for (int vy = 0; vy < VIEW_TY; vy++) {
    for (int vx = 0; vx < VIEW_TX; vx++) {
      float wx = camx + (vx - VIEW_TX / 2 + 0.5f);
      float wy = camy - (vy - VIEW_TY / 2 + 0.5f);  // 屏幕下=世界南
      int tx = int(std::floor(wx)), ty = int(std::floor(wy));
      uint16_t c = (tx < 0 || ty < 0 || tx >= s.map_w || ty >= s.map_h)
                       ? rgb565(6, 6, 10)
                       : biomeColor(s.biome, tx, ty);
      drawTile(d, vx * TILE, vy * TILE, c);
    }
  }
  // 实体（自身屏幕恒居中）
  for (int i = 0; i < POOL_CAP; i++) {
    const Ent& e = s.pool.ents[i];
    if (!e.used() || e.eid == s.self_eid) continue;
    int sx = int((e.xq / 4.0f - camx + VIEW_TX / 2 - 0.5f) * TILE);
    int sy = int((camy - e.yq / 4.0f + VIEW_TY / 2 - 0.5f) * TILE);
    if (sx < -TILE || sy < -TILE || sx >= SCR_W || sy >= SCR_H) continue;
    uint16_t c;
    int w;
    switch (e.kind) {
      case 2: c = rgb565(200, 40, 40); w = e.model >= 40 ? 12 : 8; break;  // 怪（大模型更大）
      case 3: c = rgb565(60, 120, 240); w = 10; break;                     // NPC
      case 4: c = rgb565(240, 200, 40); w = 5; break;                      // 掉落
      case 5: c = rgb565(60, 220, 220); w = 12; break;                     // 传送口
      default: c = rgb565(230, 230, 230); w = 9; break;                    // 玩家
    }
    int cx = sx + TILE / 2, cy = sy + TILE / 2;
    d.fillRect(cx - w / 2, cy - w / 2, w, w, c);
    if (e.kind == 2) {  // 头顶血条（有 MobHp 前恒满，骨架占位）
      d.fillRect(cx - 6, cy - w / 2 - 4, 12, 2, rgb565(20, 20, 20));
      d.fillRect(cx - 6, cy - w / 2 - 4, 12, 2, rgb565(210, 60, 60));
    }
  }
  // 自身：白圆点 + 朝向
  d.fillRect(SCR_W / 2 - 4, SCR_H / 2 - 4, 8, 8, rgb565(255, 255, 255));
  // HUD：顶部 12px 状态条（HP 红 / MP 蓝 / EXP 黄），底部 8px 信息带
  d.fillRect(0, 0, SCR_W, 12, rgb565(10, 10, 14));
  int hpw = st_bar(s.st.hp, s.st.hp_max, 60);
  int mpw = st_bar(s.st.mp, s.st.mp_max, 60);
  int expw = st_bar(s.st.exp, s.st.next_exp, 44);
  d.fillRect(2, 2, 60, 4, rgb565(50, 12, 12));
  d.fillRect(2, 2, hpw, 4, rgb565(220, 50, 50));
  d.fillRect(2, 7, 60, 4, rgb565(12, 20, 50));
  d.fillRect(2, 7, mpw, 4, rgb565(60, 110, 230));
  d.fillRect(66, 2, expw, 3, rgb565(230, 210, 70));
  char tag[48];
  snprintf(tag, sizeof tag, "L%u M%u %c%c", s.st.level, s.map_id, s.entered ? 'E' : '-',
           s.pool.live() > 0 ? 'V' : '-');  // 无字库：ASCII 摘要走 stdout，条为屏上信息
  (void)tag;
  d.fillRect(0, SCR_H - 8, SCR_W, 8, rgb565(8, 8, 12));
  d.fillRect(2, SCR_H - 6, std::min(SCR_W - 4, int(s.n_hit * 3)), 4, rgb565(240, 160, 40));  // 战斗活跃度
}

}  // namespace fw
