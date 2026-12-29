// sim/gui_win32.cpp — 小喵机模拟器（Win32/GDI 图形前端）。
// 复用 F 线同一套 Session / DrawBuf / drawScene / HAL：屏幕上就是真机 160×128 RGB565
// 帧缓冲的整数倍放大，六键（上下左右 + A/B）支持键盘与鼠标点按。
//
// 用法：
//   fw_gui --server 127.0.0.1:7777 [--name FwSim] [--class 1] [--scale 3] [--hidden]
//   fw_gui --replay ../test/replay_p5_low.bin [--speed 800]
// 取证/自动化：
//   --shot out.bmp --shot-after-ms 5000 --quit     进场 5s 后存整机截图并退出
//   --auto-demo                                    进场后东移 2s 再 A 键（截图有活体/战斗条）
//   F12 随时存 fwsim_ui_*.bmp
//
// 注意：固件侧尚未接 register/login（见 TODO 内测 B5 备注），联机请用开发档服务端
//（无 accounts.json 或 -accounts off）。账号模式下 welcome.auth_mode=1，会在状态行提示。
#if !defined(_WIN32)
#error "fw_gui 仅支持 Windows（MinGW-w64 / MSVC）"
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "game/scene.h"
#include "game/session.h"
#include "hal/hal.h"

namespace fw {
namespace {

// ---------- 设备逻辑布局（1× 逻辑单位，最终整机 ×scale） ----------
constexpr int DEV_W = 216, DEV_H = 272;
constexpr int LCD_X = 28, LCD_Y = 42;  // 160×128 屏在机身上的位置
constexpr int LCD_W = SCR_W, LCD_H = SCR_H;

struct Rc {
  int x, y, w, h;
};
RECT rect(Rc r) { return RECT{r.x, r.y, r.x + r.w, r.y + r.h}; }

constexpr Rc BODY{10, 18, 196, 246};
constexpr Rc BEZEL{24, 38, 168, 136};
constexpr Rc KEY_UP{53, 196, 18, 18};
constexpr Rc KEY_DOWN{53, 232, 18, 18};
constexpr Rc KEY_LEFT{35, 214, 18, 18};
constexpr Rc KEY_RIGHT{71, 214, 18, 18};
constexpr Rc BTN_A{140, 194, 24, 24};
constexpr Rc BTN_B{168, 218, 24, 24};
constexpr Rc STATUS_RC{12, 176, 192, 10};
constexpr Rc HINT_RC{10, 250, 196, 12};

// 颜色（GDI 用 COLORREF；帧缓冲像素用 0x00RRGGBB）
constexpr COLORREF C_BG = RGB(16, 17, 21);
constexpr COLORREF C_BODY = RGB(242, 196, 30);
constexpr COLORREF C_BODY_EDGE = RGB(198, 154, 18);
constexpr COLORREF C_EAR_IN = RGB(244, 118, 38);
constexpr COLORREF C_BEZEL = RGB(28, 27, 32);
constexpr COLORREF C_BEZEL_EDGE = RGB(72, 70, 80);
constexpr COLORREF C_BTN = RGB(52, 52, 58);
constexpr COLORREF C_BTN_EDGE = RGB(30, 30, 34);
constexpr COLORREF C_BTN_DOWN = RGB(250, 158, 48);
constexpr COLORREF C_BTN_DOWN_EDGE = RGB(210, 120, 24);
constexpr COLORREF C_GLYPH = RGB(212, 212, 218);
constexpr COLORREF C_BROWN = RGB(116, 88, 16);
constexpr COLORREF C_LED_ON = RGB(255, 76, 40);
constexpr COLORREF C_LED_OFF = RGB(96, 84, 64);

// ---------- 运行参数 ----------
struct Options {
  std::string server = "127.0.0.1:7777";
  std::string replay;
  std::string name = "FwSim";
  std::string shot;
  uint32_t speed = 800;
  uint32_t shotAfterMs = 5000;
  uint32_t holdSec = 0;
  uint8_t cls = 1;
  int scale = 3;
  bool hidden = false;
  bool autoDemo = false;
  bool quitAfterShot = false;
  bool verbose = false;
} opt;

// ---------- 界面/输入全局 ----------
HWND gHwnd = nullptr;
HDC gMemDC = nullptr;
HBITMAP gDib = nullptr;
uint32_t* gPix = nullptr;
int gClientW = 0, gClientH = 0;
HFONT gFontInfo = nullptr, gFontHint = nullptr, gFontKey = nullptr;
bool gRunning = true;

Session* gSes = nullptr;
Hal* gHal = nullptr;
bool gIsReplay = false;
std::atomic<bool> gPumpStop{false};
std::atomic<bool> gReplayEof{false};
std::mutex gQmu;
std::deque<std::vector<uint8_t>> gQ;

struct Held {
  bool up = false, down = false, left = false, right = false, a = false, b = false;
};
Held gKey, gMouse;
int gSentDir = -1;
int gDemoPhase = 0;
uint64_t gDemoUntil = 0;
uint64_t gLastPing = 0, gLastTitle = 0, gLastRender = 0;
bool gShotDone = false;
int gShotSeq = 0;
int gRendered = 0;

inline std::wstring W(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
  if (n <= 0) return std::wstring();
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), &w[0], n);
  return w;
}

std::string baseName(const std::string& p) {
  size_t s = p.find_last_of("\\/");
  return s == std::string::npos ? p : p.substr(s + 1);
}

// ---------- 绘制辅助 ----------
void fillRound(HDC dc, Rc r, int rad, COLORREF fill, COLORREF edge) {
  HBRUSH br = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, edge);
  HGDIOBJ ob = SelectObject(dc, br);
  HGDIOBJ op = SelectObject(dc, pen);
  RoundRect(dc, r.x, r.y, r.x + r.w, r.y + r.h, rad, rad);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(br);
  DeleteObject(pen);
}

void fillEllipse(HDC dc, Rc r, COLORREF fill, COLORREF edge) {
  HBRUSH br = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, edge);
  HGDIOBJ ob = SelectObject(dc, br);
  HGDIOBJ op = SelectObject(dc, pen);
  Ellipse(dc, r.x, r.y, r.x + r.w, r.y + r.h);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(br);
  DeleteObject(pen);
}

void tri(HDC dc, POINT a, POINT b, POINT c, COLORREF fill, COLORREF edge) {
  HBRUSH br = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, edge);
  HGDIOBJ ob = SelectObject(dc, br);
  HGDIOBJ op = SelectObject(dc, pen);
  POINT p[3] = {a, b, c};
  Polygon(dc, p, 3);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(br);
  DeleteObject(pen);
}

void text(HDC dc, const std::string& s, Rc r, HFONT f, COLORREF c, UINT flags) {
  HGDIOBJ of = SelectObject(dc, f);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, c);
  RECT rr = rect(r);
  DrawTextW(dc, W(s).c_str(), -1, &rr, flags);
  SelectObject(dc, of);
}

bool heldUp() { return gKey.up || gMouse.up; }
bool heldDown() { return gKey.down || gMouse.down; }
bool heldLeft() { return gKey.left || gMouse.left; }
bool heldRight() { return gKey.right || gMouse.right; }
bool heldA() { return gKey.a || gMouse.a; }
bool heldB() { return gKey.b || gMouse.b; }

int dirFromHeld() {
  int dx = (heldRight() ? 1 : 0) - (heldLeft() ? 1 : 0);
  int dy = (heldUp() ? 1 : 0) - (heldDown() ? 1 : 0);  // 世界 y+ = 北
  if (!dx && !dy) return 8;
  // 0=N 顺时针：dy>0 上，dy<0 下
  static const int table[3][3] = {{5, 4, 3}, {6, 8, 2}, {7, 0, 1}};
  return table[dy < 0 ? 0 : (dy > 0 ? 2 : 1)][dx + 1];
}

// ---------- 设备画面绘制 ----------
void drawChrome(HDC dc, const Session& s) {
  // 机身阴影
  fillRound(dc, Rc{13, 22, 196, 246}, 36, RGB(6, 7, 9), RGB(6, 7, 9));
  // 猫耳（先画，机身盖住耳根）
  tri(dc, POINT{44, 34}, POINT{54, 4}, POINT{76, 34}, C_BODY, C_BODY_EDGE);
  tri(dc, POINT{52, 31}, POINT{57, 12}, POINT{68, 31}, C_EAR_IN, C_EAR_IN);
  tri(dc, POINT{172, 34}, POINT{162, 4}, POINT{140, 34}, C_BODY, C_BODY_EDGE);
  tri(dc, POINT{164, 31}, POINT{159, 12}, POINT{148, 31}, C_EAR_IN, C_EAR_IN);
  // 机身
  fillRound(dc, BODY, 36, C_BODY, C_BODY_EDGE);
  // 电源灯
  fillEllipse(dc, Rc{15, 22, 7, 7}, s.entered ? C_LED_ON : C_LED_OFF,
              s.entered ? RGB(255, 140, 90) : RGB(74, 66, 52));
  // 屏框（屏内像素稍后按帧缓冲写入）
  fillRound(dc, BEZEL, 10, C_BEZEL, C_BEZEL_EDGE);
  // 屏下状态行
  std::string st;
  if (gIsReplay) {
    st = "回放 " + baseName(opt.replay);
  } else {
    st = opt.server;
  }
  if (gIsReplay && gReplayEof) st += " · 回放结束";
  else if (gHal && gHal->failed()) st += " · 连接断开";
  else if (s.entered) {
    st += " · 已进场 Lv" + std::to_string(s.st.level) + " · 实体" + std::to_string(s.pool.live());
  } else if (s.auth_mode == 1) {
    st += " · 账号模式未接（请用开发档）";
  } else {
    st += " · 等待进场";
  }
  if (s.last_err) st += " · 错误" + std::to_string(s.last_err);
  text(dc, st, STATUS_RC, gFontInfo, C_BROWN, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

  // 十字键
  auto keyFace = [&](Rc r, bool down) {
    fillRound(dc, r, 6, down ? C_BTN_DOWN : C_BTN, down ? C_BTN_DOWN_EDGE : C_BTN_EDGE);
  };
  keyFace(KEY_UP, heldUp());
  keyFace(KEY_DOWN, heldDown());
  keyFace(KEY_LEFT, heldLeft());
  keyFace(KEY_RIGHT, heldRight());
  fillEllipse(dc, Rc{57, 218, 10, 10}, RGB(36, 36, 42), RGB(26, 26, 30));
  // 方向箭头
  COLORREF glyph = heldUp() || heldDown() || heldLeft() || heldRight() ? RGB(70, 48, 10) : C_GLYPH;
  tri(dc, POINT{62, 201}, POINT{57, 210}, POINT{67, 210}, glyph, glyph);
  tri(dc, POINT{62, 245}, POINT{57, 236}, POINT{67, 236}, glyph, glyph);
  tri(dc, POINT{40, 223}, POINT{49, 218}, POINT{49, 228}, glyph, glyph);
  tri(dc, POINT{84, 223}, POINT{75, 218}, POINT{75, 228}, glyph, glyph);

  // A / B
  fillEllipse(dc, BTN_A, heldA() ? C_BTN_DOWN : C_BTN, heldA() ? C_BTN_DOWN_EDGE : C_BTN_EDGE);
  fillEllipse(dc, BTN_B, heldB() ? C_BTN_DOWN : C_BTN, heldB() ? C_BTN_DOWN_EDGE : C_BTN_EDGE);
  text(dc, "A", Rc{BTN_A.x, BTN_A.y + 1, BTN_A.w, BTN_A.h}, gFontKey,
       heldA() ? RGB(60, 40, 8) : C_GLYPH, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  text(dc, "B", Rc{BTN_B.x, BTN_B.y + 1, BTN_B.w, BTN_B.h}, gFontKey,
       heldB() ? RGB(60, 40, 8) : C_GLYPH, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  // 底部按键提示
  text(dc, "方向键移动 · J 攻击 · K 拾取 · F12 截图", HINT_RC, gFontHint, C_BROWN,
       DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void writeLcd(const DrawBuf& d) {
  const int S = opt.scale;
  uint32_t* base = gPix + size_t(LCD_Y * S) * size_t(gClientW) + size_t(LCD_X * S);
  for (int y = 0; y < LCD_H; y++) {
    uint32_t* row = base + size_t(y) * size_t(S) * size_t(gClientW);
    for (int x = 0; x < LCD_W; x++) {
      uint16_t c = d.px[size_t(y) * LCD_W + x];
      int r = int((c >> 11) & 31) * 255 / 31;
      int g = int((c >> 5) & 63) * 255 / 63;
      int b = int(c & 31) * 255 / 31;
      uint32_t col = (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
      for (int dy = 0; dy < S; dy++) {
        uint32_t* p = row + size_t(dy) * size_t(gClientW);
        for (int dx = 0; dx < S; dx++) p[dx] = col;
      }
      row += S;
    }
  }
}

void renderFrame(const DrawBuf& d) {
  // 背景直接用 CPU 填充（DIB 是 top-down 32 位，内存布局 B,G,R,0）
  const size_t n = size_t(gClientW) * size_t(gClientH);
  const uint32_t bg = 0x00101115u;
  for (size_t i = 0; i < n; i++) gPix[i] = bg;

  HDC dc = gMemDC;
  drawChrome(dc, *gSes);
  GdiFlush();     // GDI 批处理落进 DIB 后再按像素写屏
  writeLcd(d);
  GdiFlush();
}

void presentToWindow(HDC dc) {
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = gClientW;
  bi.bmiHeader.biHeight = -gClientH;  // top-down
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  SetDIBitsToDevice(dc, 0, 0, gClientW, gClientH, 0, 0, 0, gClientH, gPix, &bi, DIB_RGB_COLORS);
}

bool saveBmp(const std::string& path) {
  BITMAPFILEHEADER bf{};
  BITMAPINFOHEADER bi{};
  const int rowRaw = gClientW * 3;
  const int rowPad = (4 - rowRaw % 4) % 4;
  const int rowBytes = rowRaw + rowPad;
  bf.bfType = 0x4D42;
  bf.bfOffBits = sizeof(bf) + sizeof(bi);
  bf.bfSize = bf.bfOffBits + DWORD(rowBytes) * DWORD(gClientH);
  bi.biSize = sizeof(bi);
  bi.biWidth = gClientW;
  bi.biHeight = gClientH;  // bottom-up
  bi.biPlanes = 1;
  bi.biBitCount = 24;
  bi.biCompression = BI_RGB;
  bi.biSizeImage = DWORD(rowBytes) * DWORD(gClientH);

  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  fwrite(&bf, sizeof(bf), 1, f);
  fwrite(&bi, sizeof(bi), 1, f);
  std::vector<uint8_t> row(size_t(rowBytes), 0);
  for (int y = gClientH - 1; y >= 0; y--) {
    const uint32_t* p = gPix + size_t(y) * size_t(gClientW);
    for (int x = 0; x < gClientW; x++) {
      row[size_t(x) * 3 + 0] = uint8_t(p[x] & 0xFF);         // B
      row[size_t(x) * 3 + 1] = uint8_t((p[x] >> 8) & 0xFF);  // G
      row[size_t(x) * 3 + 2] = uint8_t((p[x] >> 16) & 0xFF); // R
    }
    fwrite(row.data(), 1, size_t(rowBytes), f);
  }
  fclose(f);
  return true;
}

void takeShot(const std::string& path) {
  printf("[fw_gui] shot: %s (%s)\n", path.c_str(), saveBmp(path) ? "ok" : "FAIL");
  fflush(stdout);
}

void f12Shot() {
  SYSTEMTIME st;
  GetLocalTime(&st);
  char buf[128];
  snprintf(buf, sizeof buf, "fwsim_ui_%04d%02d%02d_%02d%02d%02d_%d.bmp", st.wYear, st.wMonth,
           st.wDay, st.wHour, st.wMinute, st.wSecond, ++gShotSeq);
  takeShot(buf);
}

// ---------- 会话输入 ----------
void pushDir() {
  if (!gSes || !gSes->entered) return;
  int d = dirFromHeld();
  if (d != gSentDir) {
    gSentDir = d;
    gSes->move(uint8_t(d));
  }
}

uint32_t nearestDrop(const Session& s) {
  uint32_t best = 0;
  float bd = 1e9f;
  for (int i = 0; i < POOL_CAP; i++) {
    const Ent& e = s.pool.ents[i];
    if (!e.used() || e.kind != 4) continue;  // 4=掉落
    float dx = float(int(e.xq) - int(s.self_xq)) / 4.0f;
    float dy = float(int(e.yq) - int(s.self_yq)) / 4.0f;
    float d = dx * dx + dy * dy;
    if (d < bd) {
      bd = d;
      best = e.eid;
    }
  }
  return best;
}

void doAttack() {
  if (gSes && gSes->entered) gSes->act(1);
}

void doPickup() {
  if (!gSes || !gSes->entered) return;
  uint32_t t = nearestDrop(*gSes);
  if (t) gSes->act(10, t);
}

void releaseAll() {
  gKey = Held{};
  gMouse = Held{};
  if (gSes && gSes->entered && gSentDir != 8) {
    gSentDir = 8;
    gSes->move(8);
  }
}

// ---------- 鼠标命中 ----------
enum class Hit { None, Up, Down, Left, Right, A, B };

bool inRc(int x, int y, Rc r) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

Hit hitTest(int x, int y) {
  if (inRc(x, y, KEY_UP)) return Hit::Up;
  if (inRc(x, y, KEY_DOWN)) return Hit::Down;
  if (inRc(x, y, KEY_LEFT)) return Hit::Left;
  if (inRc(x, y, KEY_RIGHT)) return Hit::Right;
  auto inCircle = [&](Rc r) {
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    int dx = x - cx, dy = y - cy;
    int rad = r.w / 2;
    return dx * dx + dy * dy <= rad * rad + 1;
  };
  if (inCircle(BTN_A)) return Hit::A;
  if (inCircle(BTN_B)) return Hit::B;
  return Hit::None;
}

void mouseDown(int px, int py) {
  int lx = px / opt.scale, ly = py / opt.scale;
  Hit h = hitTest(lx, ly);
  switch (h) {
    case Hit::Up: gMouse.up = true; break;
    case Hit::Down: gMouse.down = true; break;
    case Hit::Left: gMouse.left = true; break;
    case Hit::Right: gMouse.right = true; break;
    case Hit::A:
      gMouse.a = true;
      if (!gKey.a) doAttack();
      break;
    case Hit::B:
      gMouse.b = true;
      if (!gKey.b) doPickup();
      break;
    default:
      break;
  }
  if (h != Hit::None) {
    pushDir();
    SetCapture(gHwnd);
  }
}

void mouseUp() {
  bool hadDir = gMouse.up || gMouse.down || gMouse.left || gMouse.right;
  gMouse = Held{};
  if (hadDir) pushDir();
  ReleaseCapture();
}

// ---------- 窗口过程 ----------
void updateTitle() {
  std::string t = "小喵机模拟器 · ";
  t += gIsReplay ? ("回放 " + baseName(opt.replay)) : opt.server;
  if (gReplayEof) t += " · 回放结束";
  else if (gHal && gHal->failed()) t += " · 连接断开";
  else if (gSes && gSes->entered) t += " · 已进场 Lv" + std::to_string(gSes->st.level);
  else t += " · 等待进场";
  t += " · " + std::to_string(opt.scale) + "× · " + std::to_string(gRendered) + " 帧";
  SetWindowTextW(gHwnd, W(t).c_str());
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_CLOSE:
      gRunning = false;
      DestroyWindow(h);
      return 0;
    case WM_DESTROY:
      gHwnd = nullptr;
      PostQuitMessage(0);
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      presentToWindow(dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_KILLFOCUS:
      releaseAll();
      return 0;
    case WM_KEYDOWN: {
      bool repeat = (l & (1 << 30)) != 0;
      (void)repeat;
      switch (w) {
        case VK_UP:
        case 'W':
          gKey.up = true;
          pushDir();
          return 0;
        case VK_DOWN:
        case 'S':
          gKey.down = true;
          pushDir();
          return 0;
        case VK_LEFT:
        case 'A':
          gKey.left = true;
          pushDir();
          return 0;
        case VK_RIGHT:
        case 'D':
          gKey.right = true;
          pushDir();
          return 0;
        case 'J':
        case VK_SPACE:
          if (!gKey.a) {
            gKey.a = true;
            if (!gMouse.a) doAttack();
          }
          return 0;
        case 'K':
          if (!gKey.b) {
            gKey.b = true;
            if (!gMouse.b) doPickup();
          }
          return 0;
        case VK_F12:
          f12Shot();
          return 0;
        case VK_ESCAPE:
          gRunning = false;
          DestroyWindow(h);
          return 0;
        default:
          break;
      }
      break;
    }
    case WM_KEYUP:
      switch (w) {
        case VK_UP:
        case 'W':
          gKey.up = false;
          pushDir();
          return 0;
        case VK_DOWN:
        case 'S':
          gKey.down = false;
          pushDir();
          return 0;
        case VK_LEFT:
        case 'A':
          gKey.left = false;
          pushDir();
          return 0;
        case VK_RIGHT:
        case 'D':
          gKey.right = false;
          pushDir();
          return 0;
        case 'J':
        case VK_SPACE:
          gKey.a = false;
          return 0;
        case 'K':
          gKey.b = false;
          return 0;
        default:
          break;
      }
      break;
    case WM_LBUTTONDOWN:
      SetFocus(h);
      mouseDown(GET_X_LPARAM(l), GET_Y_LPARAM(l));
      return 0;
    case WM_LBUTTONUP:
      mouseUp();
      return 0;
    default:
      break;
  }
  return DefWindowProcW(h, m, w, l);
}

// ---------- 网络泵 ----------
void pumpLoop() {
  while (!gPumpStop) {
    std::vector<uint8_t> raw;
    if (gHal->nextRawFrame(raw)) {
      std::lock_guard<std::mutex> lk(gQmu);
      if (gQ.size() > 2048) gQ.pop_front();  // 防御：UI 卡顿时不无限涨
      gQ.push_back(std::move(raw));
    } else if (gIsReplay) {
      gReplayEof = true;
      break;
    } else {
      Sleep(5);  // live 超时不忙转（nextRawFrame 内部也已有 ≤100ms 轮询）
    }
  }
}

void drainFrames() {
  std::deque<std::vector<uint8_t>> local;
  {
    std::lock_guard<std::mutex> lk(gQmu);
    local.swap(gQ);
  }
  for (auto& raw : local) gSes->step(raw);
}

// ---------- 主程序 ----------
void usage() {
  printf(
      "fw_gui — 小喵机模拟器（Windows 图形前端，160×128 ×scale）\n"
      "用法:\n"
      "  fw_gui [--server host:port] [--name FwSim] [--class 1|2|3] [--scale N]\n"
      "         [--replay file.bin] [--speed 800] [--auto-demo] [--hidden]\n"
      "         [--shot out.bmp] [--shot-after-ms 5000] [--quit] [--hold SEC]\n"
      "         [--verbose]\n"
      "键位: 方向键/WASD 移动 · J/空格=A 智能攻击 · K=B 拾取 · F12 截图 · Esc 退出\n"
      "说明: 固件尚未接 register/login，联机请用开发档服务端（无 accounts.json 或 -accounts off）。\n");
}

}  // namespace

int runGui(int argc, char** argv);
}  // namespace fw

int main(int argc, char** argv) { return fw::runGui(argc, argv); }

namespace fw {
int runGui(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  SetConsoleOutputCP(CP_UTF8);

  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&](const char* def) -> std::string { return i + 1 < argc ? argv[++i] : def; };
    auto nextInt = [&](int def) -> int { std::string s = next(""); return s.empty() ? def : atoi(s.c_str()); };
    if (a == "--server") opt.server = next("127.0.0.1:7777");
    else if (a == "--replay") opt.replay = next("");
    else if (a == "--name") opt.name = next("FwSim");
    else if (a == "--class") opt.cls = uint8_t(nextInt(1));
    else if (a == "--scale") opt.scale = nextInt(3);
    else if (a == "--speed") opt.speed = uint32_t(nextInt(800));
    else if (a == "--shot") opt.shot = next("");
    else if (a == "--shot-after-ms") opt.shotAfterMs = uint32_t(nextInt(5000));
    else if (a == "--quit") opt.quitAfterShot = true;
    else if (a == "--hold") opt.holdSec = uint32_t(nextInt(0));
    else if (a == "--auto-demo") opt.autoDemo = true;
    else if (a == "--hidden") opt.hidden = true;
    else if (a == "--verbose") opt.verbose = true;
    else if (a == "-h" || a == "--help") {
      usage();
      return 0;
    } else {
      printf("[fw_gui] unknown arg: %s\n", a.c_str());
      usage();
      return 1;
    }
  }
  if (opt.scale < 1) opt.scale = 1;
  if (opt.scale > 6) opt.scale = 6;
  gIsReplay = !opt.replay.empty();

  SetProcessDPIAware();

  // HAL 先建：连接失败/回放文件打不开就不弹空窗
  std::unique_ptr<Hal> hal;
  if (gIsReplay) {
    hal.reset(makeSimReplayHal(opt.replay.c_str(), opt.speed));
  } else {
    size_t c = opt.server.rfind(':');
    std::string host = c == std::string::npos ? opt.server : opt.server.substr(0, c);
    uint16_t port = c == std::string::npos ? 7777 : uint16_t(atoi(opt.server.substr(c + 1).c_str()));
    hal.reset(makeSimTcpHal(host, port));
  }
  if (!hal || hal->failed()) {
    std::string msg = gIsReplay ? ("回放文件打不开: " + opt.replay)
                                : ("连不上服务端: " + opt.server);
    printf("[fw_gui] %s\n", msg.c_str());
    MessageBoxW(nullptr, W(msg).c_str(), L"小喵机模拟器", MB_OK | MB_ICONERROR);
    return 4;
  }
  gHal = hal.get();

  // 自适应缩放：默认 3×，放不下就降
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  int maxS = std::min((work.right - work.left - 24) / DEV_W, (work.bottom - work.top - 64) / DEV_H);
  if (maxS < 1) maxS = 1;
  if (opt.scale > maxS) {
    printf("[fw_gui] scale %d -> %d（工作区放不下）\n", opt.scale, maxS);
    opt.scale = maxS;
  }
  gClientW = DEV_W * opt.scale;
  gClientH = DEV_H * opt.scale;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = WndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
  wc.lpszClassName = L"XiaoMiaoSimWnd";
  RegisterClassExW(&wc);

  DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  RECT wr{0, 0, gClientW, gClientH};
  AdjustWindowRectEx(&wr, style, FALSE, 0);
  int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
  int wx = work.left + ((work.right - work.left) - ww) / 2;
  int wy = work.top + ((work.bottom - work.top) - wh) / 2;
  gHwnd = CreateWindowExW(0, wc.lpszClassName, L"小喵机模拟器", style, wx, wy, ww, wh, nullptr,
                          nullptr, wc.hInstance, nullptr);
  if (!gHwnd) {
    printf("[fw_gui] CreateWindow failed: %lu\n", GetLastError());
    return 4;
  }
  printf("[fw_gui] hwnd=%p scale=%d client=%dx%d\n", (void*)gHwnd, opt.scale, gClientW, gClientH);

  // 内存 DIB（top-down 32bpp）+ 逻辑坐标映射
  HDC screen = GetDC(gHwnd);
  gMemDC = CreateCompatibleDC(screen);
  ReleaseDC(gHwnd, screen);
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = gClientW;
  bi.bmiHeader.biHeight = -gClientH;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  gDib = CreateDIBSection(gMemDC, &bi, DIB_RGB_COLORS, (void**)&gPix, nullptr, 0);
  if (!gDib || !gPix) {
    printf("[fw_gui] CreateDIBSection failed: %lu\n", GetLastError());
    return 4;
  }
  SelectObject(gMemDC, gDib);
  SetMapMode(gMemDC, MM_ANISOTROPIC);
  SetWindowExtEx(gMemDC, DEV_W, DEV_H, nullptr);
  SetViewportExtEx(gMemDC, gClientW, gClientH, nullptr);

  gFontInfo = CreateFontW(-7, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH,
                          L"Microsoft YaHei UI");
  gFontHint = CreateFontW(-7, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH,
                          L"Microsoft YaHei UI");
  gFontKey = CreateFontW(-10, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH,
                         L"Segoe UI");

  Session ses;
  ses.attach(gHal);
  ses.verbose = opt.verbose;
  gSes = &ses;
  DrawBuf db;

  if (!gIsReplay) {
    ses.enter_name = opt.name;
    ses.enter_cls = opt.cls;
    ses.hello(opt.name);
  }

  if (!opt.hidden) {
    ShowWindow(gHwnd, SW_SHOW);
    UpdateWindow(gHwnd);
    SetForegroundWindow(gHwnd);
  }

  std::thread pump(pumpLoop);

  const uint64_t start = GetTickCount64();
  uint64_t enteredAt = 0;
  bool prevEntered = false;
  gLastTitle = 0;
  gLastRender = 0;
  gLastPing = start;

  while (gRunning) {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) {
        gRunning = false;
        break;
      }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (!gRunning) break;

    drainFrames();
    const uint64_t now = GetTickCount64();

    if (ses.entered && !prevEntered) {
      prevEntered = true;
      enteredAt = now;
      gSentDir = -1;
      pushDir();
      printf("[fw_gui] entered map=%u at(%d,%d)q\n", ses.map_id, ses.self_xq, ses.self_yq);
    }

    if (!gIsReplay && ses.entered && now - gLastPing >= 2000) {
      gLastPing = now;
      ses.ping();
    }

    if (opt.autoDemo && ses.entered && enteredAt) {
      if (gDemoPhase == 0) {
        gDemoPhase = 1;
        gDemoUntil = now + 2000;
        gSentDir = 2;
        ses.move(2);  // 东移
      } else if (gDemoPhase == 1 && now >= gDemoUntil) {
        gDemoPhase = 2;
        gSentDir = 8;
        ses.move(8);
        ses.act(1);  // 智能战斗
      }
    }

    if (now - gLastRender >= 50) {  // 20fps，和真机 render 任务同节拍
      gLastRender = now;
      drawScene(db, ses);
      renderFrame(db);
      if (!opt.hidden) {
        HDC dc = GetDC(gHwnd);
        presentToWindow(dc);
        ReleaseDC(gHwnd, dc);
      }
      gRendered++;
    }

    if (now - gLastTitle >= 500) {
      gLastTitle = now;
      updateTitle();
    }

    if (!opt.shot.empty() && !gShotDone) {
      uint64_t base = enteredAt ? enteredAt : start;
      if (now - base >= opt.shotAfterMs) {
        takeShot(opt.shot);
        gShotDone = true;
        if (opt.quitAfterShot) {
          gRunning = false;
          break;
        }
      }
    }

    if (opt.holdSec && now - start >= uint64_t(opt.holdSec) * 1000u) break;

    Sleep(2);
  }

  gPumpStop = true;
  pump.join();
  if (gHwnd) DestroyWindow(gHwnd);

  printf("[fw_gui] frames=%d add=%d del=%d sync=%d hits=%d err=%d pool=%d/%d overflow=%d "
         "entered=%d\n",
         ses.n_frames, ses.n_add, ses.n_del, ses.n_sync, ses.n_hit, ses.n_err, ses.pool.live(),
         POOL_CAP, ses.pool.overflows, ses.entered ? 1 : 0);
  printf("[fw_gui] self=(%d,%d)q dir=%u\n", ses.self_xq, ses.self_yq, ses.self_dir);
  printf("[fw_gui] %s\n", ses.entered ? "GUI EXIT: 已进场" : "GUI EXIT: 未进场");

  return ses.entered ? 0 : 2;
}
}  // namespace fw
