// core/frame_stream.h — TCP 粘包/半包切帧（静态环形缓冲，Low 档 8KB 事件环双缓冲的骨架简化版）。
#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
#include "tlv_codec.h"

namespace fw {

class FrameStream {
 public:
  explicit FrameStream(size_t cap = 8192) : buf_(cap), cap_(cap) {}

  void feed(const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; i++) {
      buf_[head_ % cap_] = p[i];
      head_++;
    }
    if (head_ - tail_ > cap_) tail_ = head_ - cap_; // 溢出：丢最老（真机=背压断线重连）
  }

  // 输出一帧完整原始字节（含 7 字节头）；不足一帧返回 false。环形回绕逐字节拷。
  bool nextFrame(std::vector<uint8_t>& out) {
    if (head_ - tail_ < HEADER_SIZE) return false;
    const uint8_t* h = at(tail_);
    uint16_t len = getU16(h + 5);
    if (head_ - tail_ < HEADER_SIZE + len) return false;
    size_t total = HEADER_SIZE + len;
    out.resize(total);
    for (size_t i = 0; i < total; i++) out[i] = *at(tail_ + i);
    tail_ += total;
    return true;
  }

  // 便捷：切头返回 body 起点（零拷贝，直到下一次 feed 前有效）
  bool nextView(const uint8_t*& body, size_t& bodyLen, uint16_t& msg, uint16_t& seq) {
    if (head_ - tail_ < HEADER_SIZE) return false;
    const uint8_t* h = at(tail_);
    uint16_t len = getU16(h + 5);
    if (head_ - tail_ < HEADER_SIZE + len) return false;
    msg = getU16(h);
    seq = getU16(h + 3);
    body = at(tail_ + HEADER_SIZE);
    bodyLen = len;
    tail_ += HEADER_SIZE + len;
    return true;
  }

 private:
  const uint8_t* at(size_t idx) const { return &buf_[idx % cap_]; }
  std::vector<uint8_t> buf_;
  size_t cap_;
  size_t head_ = 0, tail_ = 0;
};

// 帧头解析（回放假包/发送共用）
inline bool parseHeader(const uint8_t* p, size_t n, uint16_t& msg, uint8_t& flags, uint16_t& seq,
                        uint16_t& len) {
  if (n < HEADER_SIZE) return false;
  msg = getU16(p);
  flags = p[2];
  seq = getU16(p + 3);
  len = getU16(p + 5);
  return n >= HEADER_SIZE + len;
}

}  // namespace fw
