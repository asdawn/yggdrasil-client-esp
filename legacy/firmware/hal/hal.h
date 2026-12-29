// hal/hal.h — 硬件抽象：仿真层（BSD/Winsock TCP + 文件回放 + 时间）与真机层（WiFi/LwIP + FreeRTOS tick）
// 同接口。骨架阶段只实现 sim；esp32 实现留硬件到位后补（开发计划 §8）。
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace fw {

class Hal {
 public:
  virtual ~Hal() {}
  // 输入：下一完整帧的原始字节（含头）。阻塞或超时返回 false。
  // replay 模式下按录制时间戳节流；live 模式即 socket recv。
  virtual bool nextRawFrame(std::vector<uint8_t>& out) = 0;
  // 输出：发送整帧原始字节（live=socket send；replay=丢弃并计数）
  virtual void sendFrame(const std::vector<uint8_t>& frame) = 0;
  virtual uint32_t nowMs() = 0;
  // 连接/回放文件是否已失败（GUI 状态行用；真机层恒 false）
  virtual bool failed() const { return false; }
};

// 回放包格式（robot -capture 产物）：u32le 距上帧毫秒 | u16le 帧长 | 帧字节（含 7 字节头）
struct ReplayReader {
  FILE* f = nullptr;
  bool openErr = false;
  bool next(std::vector<uint8_t>& out, uint32_t& delayMs);
  void close();
};

Hal* makeSimTcpHal(const std::string& host, uint16_t port);  // live：连 reliquia-server
Hal* makeSimReplayHal(const char* path, uint32_t speed_pct); // 回放：--replay

}  // namespace fw
