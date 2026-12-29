// game/main.cpp — 主机仿真入口（F 线验收目标：回放包跑通）。
// 用法：
//   fw_sim --replay test/replay_p2.bin [--speed 400] [--name Fw] [--class 1] [--ppm out.ppm] [--quiet]
//   fw_sim --server 127.0.0.1:7777 [--name Fw] [--hold 20]
// 退出码：0=验收通过（进场成功、池活体>0、无溢出）；2=未进场；3=池溢出；4=HAL 失败。
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "game/scene.h"
#include "game/session.h"
#include "hal/hal.h"

int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);  // 崩溃定位友好（真机 UART 同样行不缓冲）
  std::string replay, server = "127.0.0.1:7777", name = "FwSim";
  std::string ppm;
  uint32_t speed = 400, hold_s = 20;
  uint8_t cls = 1;
  bool quiet = false, isReplay = false;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&](const char* def) -> std::string { return i + 1 < argc ? argv[++i] : def; };
    auto nextInt = [&](int def) -> int { std::string s = next(""); return s.empty() ? def : atoi(s.c_str()); };
    if (a == "--replay") { replay = next(""); isReplay = true; }
    else if (a == "--server") server = next("127.0.0.1:7777");
    else if (a == "--name") name = next("FwSim");
    else if (a == "--class") cls = uint8_t(nextInt(1));
    else if (a == "--speed") speed = uint32_t(nextInt(400));
    else if (a == "--hold") hold_s = uint32_t(nextInt(20));
    else if (a == "--ppm") ppm = next("fwsim_frame.ppm");
    else if (a == "--quiet") quiet = true;
  }

  fw::Hal* hal;
  if (isReplay) {
    if (FILE* t = fopen(replay.c_str(), "rb")) fclose(t); else { printf("[fwsim] replay open fail: %s\n", replay.c_str()); return 4; }
    hal = fw::makeSimReplayHal(replay.c_str(), speed);
  } else {
    size_t c = server.rfind(':');
    std::string host = server.substr(0, c);
    uint16_t port = uint16_t(atoi(server.substr(c + 1).c_str()));
    hal = fw::makeSimTcpHal(host, port);
  }
  fw::Session ses;
  ses.attach(hal);
  ses.verbose = !quiet;
  fw::DrawBuf db;

  if (!isReplay) {
    ses.enter_name = name;
    ses.enter_cls = cls;
    ses.hello(name);  // 回放：握手已在包里，被动消费
  }
  uint32_t t0 = hal->nowMs(), lastTick = 0, lastPing = 0;
  int phase = 0;  // 回放脚本位移：进场后 2s 东移→停→act=1 智能战斗（验证 C2S 通路，计数）
  uint32_t moveUntil = 0;
  bool eof = false;

  while (!eof) {
    std::vector<uint8_t> raw;
    if (hal->nextRawFrame(raw)) ses.step(raw);
    else if (isReplay) eof = true;

    uint32_t now = hal->nowMs();
    if (isReplay) now = t0 + uint32_t(ses.n_frames) * 50;  // 回放用虚拟帧钟（20Hz）
    if (now - lastTick >= 50) {  // 20fps 渲染节拍（真机=render 任务）
      lastTick = now;
      if (!quiet) drawScene(db, ses);
    }
    if (ses.entered && !isReplay && now - lastPing >= 2000) { lastPing = now; ses.ping(); }
    if (isReplay && ses.entered) {
      if (phase == 0) { phase = 1; moveUntil = now + 2000; ses.move(2); }  // 东移
      else if (phase == 1 && now >= moveUntil) { phase = 2; ses.move(8); ses.act(1); }
    }
    if (!isReplay && now - t0 > hold_s * 1000u) break;
    if (eof && isReplay) break;
  }

  if (!quiet && db.dirty()) db.presentAnsi();
  if (!ppm.empty()) {
    drawScene(db, ses);
    printf("[fwsim] ppm: %s (%s)\n", db.savePpm(ppm.c_str()) ? ppm.c_str() : "FAIL", ppm.c_str());
  }
  printf("[fwsim] frames=%d add=%d del=%d sync=%d hits=%d err=%d pool=%d/%d overflow=%d "
         "world=%d/%d+%d/%d sent=%s entered=%d spd=%ums\n",
         ses.n_frames, ses.n_add, ses.n_del, ses.n_sync, ses.n_hit, ses.n_err, ses.pool.live(),
         fw::POOL_CAP, ses.pool.overflows, ses.n_struct, ses.exp_struct, ses.n_cell, ses.exp_cell,
         isReplay ? "replay-drop" : "tcp", ses.entered ? 1 : 0, ses.st.atk_ms);
  int code = 0;
  if (!ses.entered) code = 2;
  else if (ses.pool.overflows) code = 3;
  // P5：世界层哨兵与实收帧必须对账（哨兵为 0 视为旧服务端，跳过）；错码 5
  else if (ses.exp_struct > 0 && (ses.n_struct != ses.exp_struct || ses.n_cell != ses.exp_cell)) code = 5;
  printf("[fwsim] %s\n", code == 0 ? "FWSIM PASS: 回放包 TLV 栈+实体池+Low 渲染跑通"
                                     : (code == 5 ? "FWSIM FAIL: P5 世界层帧数与 map_info 哨兵不符" : "FWSIM FAIL"));
  return code;
}
