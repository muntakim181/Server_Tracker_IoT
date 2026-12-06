#include "gfx.h"
#include <Arduino.h>
#include "config.h"
#include "net.h"

U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, PIN_I2C_SCL, PIN_I2C_SDA);

namespace gfx {

void begin(uint8_t contrast) {
  u8g2.setBusClock(400000);
  u8g2.begin();
  u8g2.setContrast(contrast);
  u8g2.setFontMode(1);  // transparent text, so inverted rows work
  u8g2.setFontPosBaseline();
}

void setContrast(uint8_t contrast) { u8g2.setContrast(contrast); }
void power(bool on) { u8g2.setPowerSave(on ? 0 : 1); }

void wifiIcon(int x, int y) {
  // 9x7 at (x, y) top-left, drawn in the current colour
  if (!net::connected()) {
    if (net::reconnecting() && (millis() / 500) % 2) return;  // blink while joining
    u8g2.drawLine(x + 1, y + 1, x + 6, y + 6);
    u8g2.drawLine(x + 6, y + 1, x + 1, y + 6);
    return;
  }
  int r = net::rssi();
  int bars = r > -60 ? 4 : r > -70 ? 3 : r > -80 ? 2 : 1;
  for (int i = 0; i < 4; i++) {
    int h = 2 + i * 2 - 1;
    if (i < bars)
      u8g2.drawBox(x + i * 2, y + 7 - h, 1, h);
    else
      u8g2.drawPixel(x + i * 2, y + 6);
  }
}

void header(const char* title, const char* right, int reservePx) {
  u8g2.setDrawColor(1);
  u8g2.drawBox(0, 0, W, HEADER_H);
  u8g2.setDrawColor(0);
  wifiIcon(W - 8, 1);
  int used = 10 + reservePx;
  if (right && right[0]) {
    u8g2.setFont(FONT_S);
    int w = u8g2.getStrWidth(right);
    u8g2.drawStr(W - used - w, 8, right);
    used += w + 3;
  }
  u8g2.setFont(FONT_M);
  marquee(2, 8, title, W - used - 3, 0, HEADER_H);
  u8g2.setDrawColor(1);
}

void bar(int x, int y, int w, int h, float pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  u8g2.drawFrame(x, y, w, h);
  int fill = (int)((w - 2) * pct / 100.0f + 0.5f);
  if (fill > 0) u8g2.drawBox(x + 1, y + 1, fill, h - 2);
}

void dots(int xRight, int y, int count, int active) {
  for (int i = 0; i < count; i++) {
    int x = xRight - (count - 1 - i) * 5;
    if (i == active)
      u8g2.drawBox(x - 1, y - 1, 3, 3);
    else
      u8g2.drawPixel(x, y);
  }
}

void icon(int x, int cy, uint8_t kind) {
  int y = cy - 3;
  switch (kind) {
    case IC_OK: u8g2.drawDisc(x + 3, cy, 3); break;
    case IC_PENDING:
      u8g2.drawCircle(x + 3, cy, 3);
      u8g2.drawPixel(x + 3, cy);
      break;
    case IC_WARN: {  // filled triangle with a "!" cut out
      uint8_t fg = u8g2.getDrawColor();
      u8g2.drawTriangle(x + 3, y - 1, x - 1, y + 7, x + 7, y + 7);
      u8g2.setDrawColor(fg ? 0 : 1);
      u8g2.drawVLine(x + 3, y + 2, 3);
      u8g2.drawPixel(x + 3, y + 6);
      u8g2.setDrawColor(fg);
      break;
    }
    case IC_ERROR:
      u8g2.drawLine(x, y, x + 6, y + 6);
      u8g2.drawLine(x + 6, y, x, y + 6);
      u8g2.drawLine(x + 1, y, x + 6, y + 5);
      u8g2.drawLine(x + 5, y, x, y + 5);
      break;
    case IC_STOPPED: u8g2.drawCircle(x + 3, cy, 3); break;
    case IC_PAUSED:
      u8g2.drawBox(x + 1, y, 2, 7);
      u8g2.drawBox(x + 4, y, 2, 7);
      break;
    default: u8g2.drawHLine(x + 1, cy, 5); break;
  }
}

uint8_t containerIcon(const ContainerInfo& c) {
  switch (c.state) {
    case CS_RUNNING:
      if (c.health == CH_UNHEALTHY) return IC_WARN;
      if (c.health == CH_STARTING) return IC_PENDING;
      return IC_OK;
    case CS_RESTARTING: return IC_WARN;
    case CS_PAUSED: return IC_PAUSED;
    case CS_DEAD: return IC_ERROR;
    case CS_EXITED: return c.problem ? IC_ERROR : IC_STOPPED;
    case CS_CREATED: return IC_STOPPED;
    default: return IC_UNKNOWN;
  }
}

void scrollbar(int count, int top, int visible) {
  if (count <= visible) return;
  int trackTop = ROW_TOP, trackH = H - ROW_TOP - 1;
  int thumbH = max(4, trackH * visible / count);
  int thumbY = trackTop + (trackH - thumbH) * top / (count - visible);
  u8g2.drawVLine(W - 1, trackTop, trackH);
  u8g2.drawBox(W - 3, thumbY, 3, thumbH);
}

void graph(int x, int y, int w, int h, int count, int maxValue, const std::function<int(int)>& value) {
  for (int px = x; px < x + w; px += 2) u8g2.drawPixel(px, y);  // dotted top = maxValue
  u8g2.drawHLine(x, y + h - 1, w);
  if (maxValue <= 0) maxValue = 1;
  int n = count < w ? count : w;
  for (int k = 0; k < n; k++) {
    int i = count - n + k;
    int v = value(i);
    int px = x + w - n + k;
    if (v < 0) {  // no data: small mark on the baseline
      if (k % 2) u8g2.drawPixel(px, y + h - 2);
      continue;
    }
    int bh = (int)((long)v * (h - 1) / maxValue);
    if (v > 0 && bh < 1) bh = 1;
    if (bh > h - 1) bh = h - 1;
    if (bh) u8g2.drawVLine(px, y + h - 1 - bh, bh);
  }
}

void fit(char* out, size_t n, const char* s, int maxPx) {
  int cw = u8g2.getMaxCharWidth();
  int maxChars = cw > 0 ? maxPx / cw : 0;
  if (maxChars < 1) maxChars = 1;
  if ((size_t)maxChars >= n) maxChars = n - 1;
  size_t len = strlen(s);
  if ((int)len <= maxChars) {
    memcpy(out, s, len + 1);
    return;
  }
  memcpy(out, s, maxChars - 1);
  out[maxChars - 1] = '~';
  out[maxChars] = '\0';
}

void text(int x, int baseline, const char* s, int maxPx) {
  char buf[48];
  fit(buf, sizeof(buf), s, maxPx);
  u8g2.drawStr(x, baseline, buf);
}

void marquee(int x, int baseline, const char* s, int maxPx, int rowTop, int rowH) {
  int cw = u8g2.getMaxCharWidth();
  int maxChars = maxPx / cw;
  int len = strlen(s);
  if (len <= maxChars) {
    u8g2.drawStr(x, baseline, s);
    return;
  }
  // Scroll one character at a time with a pause at both ends.
  int overflow = len - maxChars;
  int step = (millis() / 250) % (overflow + 8);
  int offset = step < 4 ? 0 : min(step - 4, overflow);
  u8g2.setClipWindow(x, rowTop, x + maxPx, rowTop + rowH);
  u8g2.drawStr(x, baseline, s + offset);
  u8g2.setMaxClipWindow();
}

void rightText(int xRight, int baseline, const char* s) { u8g2.drawStr(xRight - u8g2.getStrWidth(s), baseline, s); }

void centerText(int baseline, const char* s) {
  int w = u8g2.getStrWidth(s);
  u8g2.drawStr(max(0, (W - w) / 2), baseline, s);
}

void row(int index, bool selected, int width) {
  if (selected) {
    u8g2.setDrawColor(1);
    u8g2.drawRBox(0, ROW_TOP + index * ROW_H, width, ROW_H, 1);
    u8g2.setDrawColor(0);
  } else {
    u8g2.setDrawColor(1);
  }
}

void rowEnd() { u8g2.setDrawColor(1); }
int rowBaseline(int index) { return ROW_TOP + index * ROW_H + 8; }
int lineBaseline(int index) { return LINE_TOP + index * LINE_H + 7; }

void fmtMB(char* out, size_t n, uint32_t mb) {
  if (mb < 1000)
    snprintf(out, n, "%luM", (unsigned long)mb);
  else if (mb < 1000UL * 1024)
    snprintf(out, n, mb < 10UL * 1024 ? "%.1fG" : "%.0fG", mb / 1024.0);
  else
    snprintf(out, n, "%.1fT", mb / 1048576.0);
}

void fmtPair(char* out, size_t n, uint32_t used, uint32_t total) {
  if (total < 1000)
    snprintf(out, n, "%lu/%luM", (unsigned long)used, (unsigned long)total);
  else if (total < 100UL * 1024)
    snprintf(out, n, "%.1f/%.1fG", used / 1024.0, total / 1024.0);
  else if (total < 1000UL * 1024)
    snprintf(out, n, "%.0f/%.0fG", used / 1024.0, total / 1024.0);
  else
    snprintf(out, n, "%.1f/%.1fT", used / 1048576.0, total / 1048576.0);
}

void fmtRate(char* out, size_t n, uint32_t b) {
  if (b < 1000)
    snprintf(out, n, "%luB", (unsigned long)b);
  else if (b < 1000UL * 1024)
    snprintf(out, n, b < 10UL * 1024 ? "%.1fK" : "%.0fK", b / 1024.0);
  else
    snprintf(out, n, b < 10UL * 1048576 ? "%.1fM" : "%.0fM", b / 1048576.0);
}

void fmtDuration(char* out, size_t n, uint32_t s) {
  if (s >= 86400)
    snprintf(out, n, "%lud %luh", (unsigned long)(s / 86400), (unsigned long)(s % 86400 / 3600));
  else if (s >= 3600)
    snprintf(out, n, "%luh %lum", (unsigned long)(s / 3600), (unsigned long)(s % 3600 / 60));
  else if (s >= 60)
    snprintf(out, n, "%lum", (unsigned long)(s / 60));
  else
    snprintf(out, n, "%lus", (unsigned long)s);
}

void fmtIp(char* out, size_t n, const uint8_t ip[4]) { snprintf(out, n, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]); }

void splash() {
  u8g2.clearBuffer();
  u8g2.drawRFrame(14, 10, 100, 32, 3);
  u8g2.setFont(FONT_L);
  centerText(25, "SERVER");
  centerText(38, "TRACKER");
  u8g2.setFont(FONT_S);
  centerText(54, "v" FW_VERSION);
  u8g2.sendBuffer();
}

void busy(const char* line1, const char* line2) {
  u8g2.clearBuffer();
  u8g2.setDrawColor(1);
  u8g2.drawRFrame(4, 14, 120, 36, 3);
  u8g2.setFont(FONT_M);
  centerText(line2 ? 29 : 35, line1);
  if (line2) {
    u8g2.setFont(FONT_S);
    centerText(41, line2);
  }
  u8g2.sendBuffer();
}

}  // namespace gfx
