#pragma once
#include <stddef.h>

// Phone alerts through ntfy (https://ntfy.sh or a self-hosted ntfy server).
// Off unless turned on in Settings > Phone alerts and a topic is set.
namespace notify {

// Poller task (may hold app::lock): queue a message. Never blocks.
void enqueue(const char* title, const char* body, bool urgent);
// Poller task, without the lock: sends at most one due message. A failed send
// is retried 3 times (after 10 s, 30 s, 90 s), then dropped.
void process();
// Blocking send, used by "Send test". Returns false with a reason in `err`.
bool send(const char* title, const char* body, bool urgent, char* err, size_t errLen);

}  // namespace notify
