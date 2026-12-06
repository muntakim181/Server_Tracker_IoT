#include "ui.h"
#include <Arduino.h>
#include "app.h"
#include "gfx.h"

namespace ui {
namespace {

const int MAX_DEPTH = 10;
Screen* stack[MAX_DEPTH];
int depth = 0;

bool dirty = true;
uint32_t lastDrawMs = 0;
bool asleep = false;
bool swallow = false;  // ignore the button presses that woke the screen

char toastText[32];
uint32_t toastUntil = 0;
uint32_t pokeMs = 0;  // last wake() from code
Screen* saver = nullptr;
bool (*saverReady)() = nullptr;

uint32_t idleMs() {
  uint32_t last = buttons::lastActivityMs();
  if ((int32_t)(pokeMs - last) > 0) last = pokeMs;
  return millis() - last;
}

void drawToast() {
  if (!toastText[0] || (int32_t)(millis() - toastUntil) >= 0) return;
  u8g2.setFont(FONT_S);
  int w = u8g2.getStrWidth(toastText) + 8;
  int x = (gfx::W - w) / 2, y = 44;
  u8g2.setDrawColor(0);
  u8g2.drawRBox(x - 1, y - 1, w + 2, 15, 3);
  u8g2.setDrawColor(1);
  u8g2.drawRBox(x, y, w, 13, 3);
  u8g2.setDrawColor(0);
  u8g2.drawStr(x + 4, y + 9, toastText);
  u8g2.setDrawColor(1);
}

void render() {
  u8g2.clearBuffer();
  u8g2.setDrawColor(1);
  {
    app::Guard g;
    if (depth) stack[depth - 1]->draw();
  }
  drawToast();
  u8g2.sendBuffer();
  lastDrawMs = millis();
  dirty = false;
}

}  // namespace

void begin(Screen* root) {
  depth = 0;
  push(root);
}

void push(Screen* s) {
  if (depth >= MAX_DEPTH) return;
  stack[depth++] = s;
  s->enter();
  dirty = true;
}

void pop() {
  if (depth <= 1) return;
  stack[depth - 1]->leave();
  depth--;
  stack[depth - 1]->resume();
  dirty = true;
}

void replace(Screen* s) {
  if (!depth) return push(s);
  stack[depth - 1]->leave();
  stack[depth - 1] = s;
  s->enter();
  dirty = true;
}

void popToRoot() {
  if (depth < 1) return;
  while (depth > 1) stack[--depth]->leave();
  stack[0]->resume();
  dirty = true;
}

Screen* top() { return depth ? stack[depth - 1] : nullptr; }

void toast(const char* msg, uint32_t ms) {
  strlcpy(toastText, msg, sizeof(toastText));
  toastUntil = millis() + ms;
  dirty = true;
}

void redraw() { dirty = true; }

void wake() {
  pokeMs = millis();
  if (asleep) {
    asleep = false;
    gfx::power(true);
  }
  dirty = true;
}

bool contains(const Screen* s) {
  for (int i = 0; i < depth; i++)
    if (stack[i] == s) return true;
  return false;
}

void setScreensaver(Screen* s, bool (*ready)()) {
  saver = s;
  saverReady = ready;
}

void loop() {
  buttons::Event e;
  while (buttons::next(e)) {
    if (asleep) {
      asleep = false;
      swallow = true;
      gfx::power(true);
      dirty = true;
      continue;
    }
    if (swallow) continue;
    if (Screen* s = top()) s->event(e);
    dirty = true;
  }
  if (swallow && !buttons::anyDown()) swallow = false;

  if (Screen* s = top()) s->tick();

  uint32_t sleepAfter = app::sleepMs();
  uint16_t frame = top() ? top()->frameMs() : FRAME_MS;
  bool awake = top() && top()->keepAwake();  // game or alert on screen: don't blank it
  uint32_t idle = idleMs();
  uint32_t clockAfter = app::clockMs();
  if (saver && clockAfter && !asleep && !awake && top() != saver && idle > clockAfter &&
      (!sleepAfter || clockAfter < sleepAfter) && (!saverReady || saverReady()))
    push(saver);
  if (!asleep && sleepAfter && !awake && idle > sleepAfter) {
    asleep = true;
    gfx::power(false);
  }
  if (!asleep && (dirty || millis() - lastDrawMs >= frame)) render();
}

}  // namespace ui
