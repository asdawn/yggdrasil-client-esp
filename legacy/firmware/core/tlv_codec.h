// core/tlv_codec.h — 零分配倾向的 TLV 编解码（与 server/internal/tlv 语义一致：
// 帧头 msg_id(u16)|flags(u8)|seq(u16)|len(u16) 小端；体 tag(u8)|len(u8)|payload；未知 tag 跳过）。
// 本头同时是 protogen 生成 messages_gen.h 的运行时依赖（fw::TlvWriter/TlvReader 方法名对齐）。
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace fw {

constexpr size_t HEADER_SIZE = 7;
constexpr size_t MAX_BODY = 65535;
constexpr size_t MAX_FIELD = 255;

inline void putU16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
inline uint16_t getU16(const uint8_t* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
inline uint32_t getU32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

class TlvWriter {
 public:
  std::vector<uint8_t> b;
  void field(uint8_t tag, const uint8_t* p, size_t n) {
    if (n > MAX_FIELD) n = MAX_FIELD; // 文本截断而非崩（与 Go 端 Bytes() 一致）
    b.push_back(tag);
    b.push_back(uint8_t(n));
    b.insert(b.end(), p, p + n);
  }
  void u8(uint8_t tag, uint8_t v) { field(tag, &v, 1); }
  void u16(uint8_t tag, uint16_t v) { uint8_t p[2]; putU16(p, v); field(tag, p, 2); }
  void u32(uint8_t tag, uint32_t v) {
    uint8_t p[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
    field(tag, p, 4);
  }
  void str(uint8_t tag, const std::string& s) { field(tag, (const uint8_t*)s.data(), s.size()); }
};

class TlvReader {
 public:
  uint8_t tag_ = 0;
  TlvReader(const uint8_t* d, size_t n) : d_(d), n_(n) {}
  bool next() {
    if (pos_ + 2 > n_) return false;
    size_t l = d_[pos_ + 1];
    if (pos_ + 2 + l > n_) return false; // 残包：停止而非跳过（前向兼容由上层处理）
    tag_ = d_[pos_];
    val_ = d_ + pos_ + 2;
    vlen_ = l;
    pos_ += 2 + l;
    return true;
  }
  uint8_t u8() const { return vlen_ >= 1 ? val_[0] : 0; }
  uint16_t u16() const { return vlen_ >= 2 ? getU16(val_) : 0; }
  uint32_t u32() const {
    return vlen_ >= 4 ? uint32_t(val_[0]) | (uint32_t(val_[1]) << 8) | (uint32_t(val_[2]) << 16) |
                           (uint32_t(val_[3]) << 24)
                       : 0;
  }
  std::string str() const { return std::string((const char*)val_, vlen_); }

 private:
  const uint8_t* d_;
  size_t n_;
  size_t pos_ = 0;
  const uint8_t* val_ = nullptr;
  size_t vlen_ = 0;
};

// 整帧封装：dst += 头+体，返回 false=体超限
inline bool appendFrame(std::vector<uint8_t>& dst, uint16_t msg, uint8_t flags, uint16_t seq,
                        const std::vector<uint8_t>& body) {
  if (body.size() > MAX_BODY) return false;
  uint8_t h[HEADER_SIZE];
  putU16(h, msg);
  h[2] = flags;
  putU16(h + 3, seq);
  putU16(h + 5, uint16_t(body.size()));
  dst.insert(dst.end(), h, h + HEADER_SIZE);
  dst.insert(dst.end(), body.begin(), body.end());
  return true;
}

}  // namespace fw
