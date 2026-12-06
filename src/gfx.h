#pragma once
#include <U8g2lib.h>
#include <functional>
#include "model.h"

extern U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2;

#define FONT_S u8g2_font_5x7_tf   // 25 chars per line
#define FONT_M u8g2_font_6x10_tf  // 21 chars per line
#define FONT_L u8g2_font_7x14B_tf

namespace gfx {

constexpr int W = 128;
constexpr int H = 64;
constexpr int HEADER_H = 10;
// Menu/list rows (FONT_M)
constexpr int ROW_TOP = 12;
constexpr int ROW_H = 10;
constexpr int ROWS = 5;
// Detail lines (FONT_S)
constexpr int LINE_TOP = 11;
constexpr int LINE_H = 9;
constexpr int LINES = 6;

enum Icon : uint8_t { IC_OK, IC_PENDING, IC_WARN, IC_ERROR, IC_STOPPED, IC_PAUSED, IC_UNKNOWN };

void begin(uint8_t contrast);
void setContrast(uint8_t contrast);
void power(bool on);

// `reservePx` keeps space free left of the WiFi icon for custom drawing (e.g. page dots).
void header(const char* title, const char* right = nullptr, int reservePx = 0);
void wifiIcon(int x, int y);
void bar(int x, int y, int w, int h, float pct);
void dots(int xRight, int y, int count, int active);
void icon(int x, int cy, uint8_t kind);  // 7x7 icon centred on cy
uint8_t containerIcon(const ContainerInfo& c);
void scrollbar(int count, int top, int visible);
// Area graph of `count` samples, newest on the right; value(i) (0 = oldest) < 0 = no data.
void graph(int x, int y, int w, int h, int count, int maxValue, const std::function<int(int)>& value);

// Text helpers (use the current font, which is monospaced).
void fit(char* out, size_t n, const char* s, int maxPx);
void text(int x, int baseline, const char* s, int maxPx);
void marquee(int x, int baseline, const char* s, int maxPx, int rowTop, int rowH);
void rightText(int xRight, int baseline, const char* s);
void centerText(int baseline, const char* s);

// Selected list rows are drawn inverted. Call row(), draw content, then rowEnd().
void row(int index, bool selected, int width = 124);
void rowEnd();
int rowBaseline(int index);
int lineBaseline(int index);

// Formatting
void fmtMB(char* out, size_t n, uint32_t mb);                     // 512M / 3.1G / 1.2T
void fmtPair(char* out, size_t n, uint32_t used, uint32_t total);  // 3.1/7.7G
void fmtRate(char* out, size_t n, uint32_t bytesPerSec);           // 1.2M / 230K / 12B
void fmtDuration(char* out, size_t n, uint32_t sec);               // 12d 4h / 3h 20m / 5m / 40s
void fmtIp(char* out, size_t n, const uint8_t ip[4]);

void splash();
void busy(const char* line1, const char* line2 = nullptr);  // draws and sends immediately

}  // namespace gfx
