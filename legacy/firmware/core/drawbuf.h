// core/drawbuf.h — RGB565 帧缓冲 + 脏矩形（ST7735 160×128 视口；真机 SPI DMA 推屏只送脏区）。
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace fw {

constexpr int SCR_W = 160, SCR_H = 128;
constexpr int TILE = 16;  // 10×8 格视口
constexpr int VIEW_TX = SCR_W / TILE, VIEW_TY = SCR_H / TILE;

inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

class DrawBuf {
 public:
  std::vector<uint16_t> px;  // 注意：必须构造器 () 初始化；{N} 会走 initializer_list 只建 1 个元素
  int dx0 = 0, dy0 = 0, dx1 = -1, dy1 = -1;  // 脏矩形（闭区间），dx1<dx0=无变化
  DrawBuf() : px(size_t(SCR_W) * SCR_H) {}

  void markAll() { dx0 = 0; dy0 = 0; dx1 = SCR_W - 1; dy1 = SCR_H - 1; }
  bool dirty() const { return dx1 >= dx0; }
  void clearDirty() { dx0 = 0; dy0 = 0; dx1 = -1; dy1 = -1; }

  inline void set(int x, int y, uint16_t c) {
    if (x < 0 || y < 0 || x >= SCR_W || y >= SCR_H) return;
    px[size_t(y) * SCR_W + x] = c;
    if (!dirty()) {
      dx0 = dx1 = x;
      dy0 = dy1 = y;
    } else {
      if (x < dx0) dx0 = x;
      if (x > dx1) dx1 = x;
      if (y < dy0) dy0 = y;
      if (y > dy1) dy1 = y;
    }
  }
  void fillRect(int x, int y, int w, int h, uint16_t c) {
    for (int j = 0; j < h; j++)
      for (int i = 0; i < w; i++) set(x + i, y + j, c);
  }
  void fillAll(uint16_t c) {
    for (size_t i = 0; i < px.size(); i++) px[i] = c;
    markAll();
  }

  // 仿真呈现：ANSI 半块（2px 高 = 1 字符行），真机此处换成 SPI DMA 只推脏矩形
  void presentAnsi() const {
    std::string out;
    out += "\x1b[H";
    for (int y = 0; y < SCR_H; y += 2) {
      for (int x = 0; x < SCR_W; x++) {
        uint16_t a = px[size_t(y) * SCR_W + x];
        uint16_t bm = (y + 1 < SCR_H) ? px[size_t(y + 1) * SCR_W + x] : a;
        int ar = (a >> 11) * 255 / 31, ag = ((a >> 5) & 63) * 255 / 63, ab = (a & 31) * 255 / 31;
        int br = (bm >> 11) * 255 / 31, bg = ((bm >> 5) & 63) * 255 / 63, bb = (bm & 31) * 255 / 31;
        char buf[64];
        snprintf(buf, sizeof buf, "\x1b[38;2;%d;%d;%d;48;2;%d;%d;%dm\xe2\x96\x80", ar, ag, ab, br, bg,
                 bb);
        out += buf;
      }
      out += "\x1b[0m\n";
    }
    fputs(out.c_str(), stdout);
    fflush(stdout);
  }

  bool savePpm(const char* path) const {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (size_t i = 0; i < px.size(); i++) {
      uint16_t c = px[i];
      uint8_t rgb[3] = {uint8_t((c >> 11) * 255 / 31), uint8_t(((c >> 5) & 63) * 255 / 63),
                        uint8_t((c & 31) * 255 / 31)};
      fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return true;
  }
};

}  // namespace fw
