// hal/sim/sim.cpp — 主机仿真 HAL：Linux(g++/POSIX) 与 Windows(MinGW/Winsock2) 同一份代码。
// 真机层（ESP32 + WiFi/LwIP + FreeRTOS）后续以同接口新增 hal/esp32/。
#include "hal/hal.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <thread>

#include "core/tlv_codec.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define FW_CLOSESOCK closesocket
#else
#include <netdb.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int sock_t;
#define FW_CLOSESOCK close
#endif

namespace fw {

static uint32_t stampMs() {
  using namespace std::chrono;
  return uint32_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// ---------- 回放包 ----------

bool ReplayReader::next(std::vector<uint8_t>& out, uint32_t& delayMs) {
  if (!f) return false;
  uint8_t h[6];
  if (fread(h, 1, 6, f) != 6) return false;
  delayMs = uint32_t(h[0]) | (uint32_t(h[1]) << 8) | (uint32_t(h[2]) << 16) | (uint32_t(h[3]) << 24);
  uint16_t len = getU16(h + 4);
  out.resize(len);
  return len == 0 || fread(out.data(), 1, len, f) == len;
}

void ReplayReader::close() {
  if (f) fclose(f);
  f = nullptr;
}

class ReplayHal : public Hal {
 public:
  ReplayHal(const char* path, uint32_t speed_pct) : speed_(speed_pct ? speed_pct : 100) {
    rd.f = fopen(path, "rb");
    openFail = !rd.f;
  }
  bool nextRawFrame(std::vector<uint8_t>& out) override {
    if (pending.empty()) {
      uint32_t d = 0;
      if (!rd.next(pending, d)) return false;  // EOF
      if (d > 400) d = 400;                    // 长静默夹到 0.4s：回放不等真实挂机空隙
      std::this_thread::sleep_for(std::chrono::milliseconds(d * 100 / speed_));
    }
    out.swap(pending);
    return true;
  }
  void sendFrame(const std::vector<uint8_t>&) override { sent++; }  // 回放：只计数
  uint32_t nowMs() override { return stampMs(); }
  bool failed() const override { return openFail; }
  bool openFail = false;
  std::atomic<int> sent{0};  // GUI 线程发送、主线程退出时读：保持无数据竞争

 private:
  ReplayReader rd;
  std::vector<uint8_t> pending;
  uint32_t speed_;
};

// ---------- TCP live ----------

class TcpHal : public Hal {
 public:
  TcpHal(const std::string& host, uint16_t port) {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
        fail = true;
        return;
    }
    fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd == INVALID_SOCKET || connect(fd, res->ai_addr, int(res->ai_addrlen)) != 0) fail = true;
    freeaddrinfo(res);
    u_long nb = 1;  // 非阻塞：recv 空转返回，由超时逻辑驱动状态机
#ifdef _WIN32
    ioctlsocket(fd, FIONBIO, &nb);
#else
    ioctl(fd, FIONBIO, &nb);
#endif
  }
  ~TcpHal() {
    if (fd != INVALID_SOCKET) FW_CLOSESOCK(fd);
  }
  bool nextRawFrame(std::vector<uint8_t>& out) override {
    for (int spins = 0; spins < 200; spins++) {  // ≤100ms 等一帧
      if (rx.size() >= HEADER_SIZE) {
        uint16_t len = getU16(&rx[0] + 5);
        if (rx.size() >= HEADER_SIZE + len) {
          out.assign(rx.begin(), rx.begin() + HEADER_SIZE + len);
          rx.erase(rx.begin(), rx.begin() + HEADER_SIZE + len);
          return true;
        }
      }
      uint8_t tmp[1024];
      int n = int(recv(fd, (char*)tmp, sizeof tmp, 0));
      if (n > 0) {
        rx.insert(rx.end(), tmp, tmp + n);
        continue;
      }
      if (n == 0) {  // 服务端关闭
        fail = true;
        return false;
      }
#ifdef _WIN32
      int e = WSAGetLastError();
      if (e != WSAEWOULDBLOCK) {
        fail = true;
        return false;
      }
#else
      if (errno != EAGAIN && errno != EWOULDBLOCK) {
        fail = true;
        return false;
      }
#endif
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;  // 超时（调用方继续 tick 渲染/心跳）
  }
  void sendFrame(const std::vector<uint8_t>& frame) override {
    size_t off = 0;
    while (off < frame.size()) {
      int n = int(send(fd, (const char*)frame.data() + off, int(frame.size() - off), 0));
      if (n <= 0) return;
      off += size_t(n);
    }
  }
  uint32_t nowMs() override { return stampMs(); }
  bool failed() const override { return fail; }
  std::atomic<bool> fail{false};

 private:
  sock_t fd = INVALID_SOCKET;
  std::vector<uint8_t> rx;
};

Hal* makeSimTcpHal(const std::string& host, uint16_t port) { return new TcpHal(host, port); }
Hal* makeSimReplayHal(const char* path, uint32_t speed_pct) { return new ReplayHal(path, speed_pct); }

}  // namespace fw
