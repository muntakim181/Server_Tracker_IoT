#include "buttons.h"
#include <Arduino.h>
#include "config.h"

namespace buttons {
namespace {

const uint8_t PINS[COUNT] = {PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_LEFT, PIN_BTN_RIGHT, PIN_BTN_OK};

struct State {
  bool raw;
  bool down;
  bool longFired;
  uint32_t rawChangedMs;
  uint32_t downSinceMs;
  uint32_t nextRepeatMs;
};

State states[COUNT];
Event queue[16];
uint8_t qHead = 0, qTail = 0;
uint32_t activityMs = 0;

void push(uint8_t id, uint8_t type) {
  uint8_t nextTail = (qTail + 1) % 16;
  if (nextTail == qHead) return;  // full: drop
  queue[qTail] = {id, type};
  qTail = nextTail;
}

}  // namespace

void begin() {
  for (uint8_t i = 0; i < COUNT; i++) {
    pinMode(PINS[i], INPUT_PULLUP);
    states[i] = {};
  }
  activityMs = millis();
}

void update() {
  uint32_t now = millis();
  for (uint8_t i = 0; i < COUNT; i++) {
    State& s = states[i];
    bool raw = digitalRead(PINS[i]) == LOW;  // INPUT_PULLUP: LOW = pressed
    if (raw != s.raw) {
      s.raw = raw;
      s.rawChangedMs = now;
    }
    if (raw != s.down && now - s.rawChangedMs >= BTN_DEBOUNCE_MS) {
      s.down = raw;
      activityMs = now;
      if (s.down) {
        s.downSinceMs = now;
        s.longFired = false;
        if (i != OK) {
          push(i, PRESS);
          s.nextRepeatMs = now + BTN_REPEAT_DELAY_MS;
        }
      } else if (i == OK && !s.longFired) {
        push(OK, PRESS);
      }
    }
    if (!s.down) continue;
    if (i == OK) {
      if (!s.longFired && now - s.downSinceMs >= BTN_LONG_MS) {
        s.longFired = true;
        push(OK, LONG);
      }
    } else if ((int32_t)(now - s.nextRepeatMs) >= 0) {
      push(i, REPEAT);
      s.nextRepeatMs = now + (now - s.downSinceMs > 2000 ? BTN_REPEAT_FAST_MS : BTN_REPEAT_MS);
    }
  }
}

bool next(Event& e) {
  if (qHead == qTail) return false;
  e = queue[qHead];
  qHead = (qHead + 1) % 16;
  return true;
}

bool anyDown() {
  for (uint8_t i = 0; i < COUNT; i++)
    if (states[i].down) return true;
  return false;
}

bool isDown(Id id) { return states[id].down; }

uint32_t lastActivityMs() { return activityMs; }

}  // namespace buttons
