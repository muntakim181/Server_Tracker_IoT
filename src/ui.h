#pragma once
#include <stdint.h>
#include "buttons.h"
#include "config.h"

class Screen {
 public:
  virtual ~Screen() {}
  virtual void enter() {}   // pushed
  virtual void resume() {}  // uncovered again after the screen above was closed
  virtual void leave() {}   // removed from the stack
  virtual void tick() {}    // every loop, without the app lock
  virtual void event(const buttons::Event& e) = 0;
  virtual void draw() = 0;  // called with app::lock() held
  virtual uint16_t frameMs() const { return FRAME_MS; }  // redraw period; games ask for more
  // Never blank the screen or start the clock while this is on top (games, alerts).
  virtual bool keepAwake() const { return frameMs() < FRAME_MS; }
};

namespace ui {

void begin(Screen* root);
void loop();
void push(Screen* s);
void pop();
void replace(Screen* s);
void popToRoot();
Screen* top();
void toast(const char* msg, uint32_t ms = 1500);
void redraw();
void wake();  // turn the screen on and count as activity (alerts)
bool contains(const Screen* s);
// Clock screensaver: pushed after app::clockMs() without a key press, if ready() says so.
void setScreensaver(Screen* s, bool (*ready)());

}  // namespace ui
