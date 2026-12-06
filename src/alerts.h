#pragma once
#include <stddef.h>
#include <stdint.h>
#include "model.h"

// Watches servers and websites for problems. The poller calls evaluate*() after
// every check (with app::lock held). A condition alerts once when it starts and
// once more ("recovered") when it clears.
namespace alerts {

struct Event {
  uint32_t ms;       // millis() when it happened
  bool isSite;
  uint32_t uid;      // server or website uid
  uint8_t bit;       // AlertBit
  bool recovered;
  char who[21];      // server / website name
  char what[40];     // "CPU 97% (limit 90%)"
};

// Poller task, app::lock held.
void evaluateServer(const ServerConfig& c, ServerState& s);
void evaluateSite(const SiteConfig& c, SiteState& s);

// UI task, take the lock themselves:
bool takeNew(Event& e);  // next new (not recovered) alert to show on screen
void raiseTest();        // fake alert for "Test alert"

// Need app::lock (held anyway inside Screen::draw):
int logCount();
bool logAt(int i, Event& e);  // 0 = newest

struct Summary {
  int total, ok, problems, pending;
};
Summary summary();  // servers + websites

}  // namespace alerts

namespace buzzer {
void begin();
void alert();  // three short beeps (if a buzzer is fitted and beeps are on)
void loop();
}  // namespace buzzer
