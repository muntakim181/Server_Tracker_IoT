#pragma once
#include <stdint.h>

namespace buttons {

enum Id : uint8_t { UP, DOWN, LEFT, RIGHT, OK, COUNT };

// UP/DOWN/LEFT/RIGHT: PRESS when pressed, then REPEAT while held.
// OK: PRESS when released quickly, LONG once when held (no PRESS afterwards).
enum Type : uint8_t { PRESS, REPEAT, LONG };

struct Event {
  uint8_t id;
  uint8_t type;
};

void begin();
void update();  // call every few milliseconds
bool next(Event& e);
bool anyDown();
bool isDown(Id id);  // currently held (debounced)
uint32_t lastActivityMs();

// True for PRESS or REPEAT of `id` (navigation keys).
inline bool is(const Event& e, Id id) { return e.id == id && e.type != LONG; }
inline bool isLong(const Event& e, Id id) { return e.id == id && e.type == LONG; }

}  // namespace buttons
