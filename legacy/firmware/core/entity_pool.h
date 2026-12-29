// core/entity_pool.h — 定容实体池（Low 档 24，无动态分配，槽位复用+版本外靠 eid 判重）。
#pragma once
#include <cstdint>
#include <cstring>
#include <string>

namespace fw {

constexpr int POOL_CAP = 24;  // 与 AOI Low tier 订阅上限对齐（服务端详细设计 §3.2）

struct Ent {
  uint32_t eid = 0;
  uint8_t kind = 0;  // 1=玩家 2=怪 3=NPC 4=掉落 5=传送口
  int32_t xq = 0, yq = 0;  // 1/4 tile 量化（u16 原值存 int32 方便插值）
  uint8_t dir = 8;   // 8=待机
  uint16_t model = 0;
  std::string name;
  bool used() const { return eid != 0; }
};

class EntityPool {
 public:
  Ent ents[POOL_CAP];
  int overflows = 0;  // 池满丢弃计数（验收：恒 0 或告警）

  Ent* find(uint32_t eid) {
    for (int i = 0; i < POOL_CAP; i++)
      if (ents[i].eid == eid && eid != 0) return &ents[i];
    return nullptr;
  }
  // 新增或原地更新（add 重复 eid=重推语义，接管/跳图后服务端会重发）
  Ent* upsert(uint32_t eid, uint8_t kind, int32_t xq, int32_t yq, uint8_t dir, uint16_t model,
              const std::string& name) {
    Ent* e = find(eid);
    if (!e) {
      for (int i = 0; i < POOL_CAP; i++) {
        if (ents[i].eid == 0) { e = &ents[i]; break; }
      }
    }
    if (!e) { overflows++; return nullptr; }
    e->eid = eid; e->kind = kind; e->xq = xq; e->yq = yq; e->dir = dir; e->model = model;
    e->name = name;
    return e;
  }
  void del(uint32_t eid) {
    for (int i = 0; i < POOL_CAP; i++)
      if (ents[i].eid == eid) { ents[i] = Ent(); return; }
  }
  int live() const {
    int n = 0;
    for (int i = 0; i < POOL_CAP; i++) if (ents[i].eid != 0) n++;
    return n;
  }
};

}  // namespace fw
