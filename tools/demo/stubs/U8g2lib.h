#pragma once
// Host shim: the subset of the U8G2 C++ API used by the tracker, on top of the real U8g2 C core.
#include "Arduino.h"
extern "C" {
#include "u8g2.h"
}
extern void onSendBuffer(u8g2_t* u);
class U8G2_SH1106_128X64_NONAME_F_HW_I2C {
 public:
  U8G2_SH1106_128X64_NONAME_F_HW_I2C(const u8g2_cb_t* r, uint8_t, uint8_t, uint8_t) { u8g2_Setup_sh1106_128x64_noname_f(&u, r, u8x8_byte_empty, u8x8_dummy_cb); }
  bool begin() { u8g2_InitDisplay(&u); return true; }
  void setBusClock(uint32_t) {}
  void setContrast(uint8_t) {}
  void setPowerSave(uint8_t) {}
  void clearBuffer() { u8g2_ClearBuffer(&u); }
  void sendBuffer() { onSendBuffer(&u); }
  void setFont(const uint8_t* f) { u8g2_SetFont(&u, f); }
  void setFontMode(uint8_t m) { u8g2_SetFontMode(&u, m); }
  void setFontPosBaseline() { u8g2_SetFontPosBaseline(&u); }
  void setDrawColor(uint8_t c) { u8g2_SetDrawColor(&u, c); }
  uint8_t getDrawColor() { return u8g2_GetDrawColor(&u); }
  u8g2_uint_t drawStr(u8g2_uint_t x, u8g2_uint_t y, const char* s) { return u8g2_DrawStr(&u, x, y, s); }
  u8g2_uint_t getStrWidth(const char* s) { return u8g2_GetStrWidth(&u, s); }
  int8_t getMaxCharWidth() { return u8g2_GetMaxCharWidth(&u); }
  void drawBox(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t w, u8g2_uint_t h) { u8g2_DrawBox(&u, x, y, w, h); }
  void drawFrame(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t w, u8g2_uint_t h) { u8g2_DrawFrame(&u, x, y, w, h); }
  void drawRBox(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t w, u8g2_uint_t h, u8g2_uint_t r) { u8g2_DrawRBox(&u, x, y, w, h, r); }
  void drawRFrame(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t w, u8g2_uint_t h, u8g2_uint_t r) { u8g2_DrawRFrame(&u, x, y, w, h, r); }
  void drawHLine(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t w) { u8g2_DrawHLine(&u, x, y, w); }
  void drawVLine(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t h) { u8g2_DrawVLine(&u, x, y, h); }
  void drawLine(u8g2_uint_t a, u8g2_uint_t b, u8g2_uint_t c, u8g2_uint_t d) { u8g2_DrawLine(&u, a, b, c, d); }
  void drawPixel(u8g2_uint_t x, u8g2_uint_t y) { u8g2_DrawPixel(&u, x, y); }
  void drawDisc(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t r) { u8g2_DrawDisc(&u, x, y, r, U8G2_DRAW_ALL); }
  void drawCircle(u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t r) { u8g2_DrawCircle(&u, x, y, r, U8G2_DRAW_ALL); }
  void drawTriangle(int16_t a, int16_t b, int16_t c, int16_t d, int16_t e, int16_t f) { u8g2_DrawTriangle(&u, a, b, c, d, e, f); }
  void setClipWindow(u8g2_uint_t a, u8g2_uint_t b, u8g2_uint_t c, u8g2_uint_t d) { u8g2_SetClipWindow(&u, a, b, c, d); }
  void setMaxClipWindow() { u8g2_SetMaxClipWindow(&u); }
  template <class P> void writeBufferPBM(P&) {}
  u8g2_t u;
};
