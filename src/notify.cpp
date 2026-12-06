#include "notify.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "app.h"

namespace notify {
namespace {

struct Msg {
  char title[48];
  char body[40];
  bool urgent;
  uint8_t tries;
  uint32_t dueMs;
};

const int OUTBOX_LEN = 6;
const uint8_t MAX_TRIES = 4;  // first attempt + 3 retries
const uint32_t RETRY_MS[] = {10000, 30000, 90000};
Msg outbox[OUTBOX_LEN];  // poller task only
int head = 0, count = 0;

}  // namespace

void enqueue(const char* title, const char* body, bool urgent) {
  if (count == OUTBOX_LEN) {  // full: drop the oldest
    head = (head + 1) % OUTBOX_LEN;
    count--;
  }
  Msg& m = outbox[(head + count) % OUTBOX_LEN];
  strlcpy(m.title, title, sizeof(m.title));
  strlcpy(m.body, body, sizeof(m.body));
  m.urgent = urgent;
  m.tries = 0;
  m.dueMs = millis();
  count++;
}

void process() {
  if (!count || !WiFi.isConnected()) return;
  Msg& m = outbox[head];
  if ((int32_t)(millis() - m.dueMs) < 0) return;
  if (!app::settings.notifyOn) {  // turned off meanwhile: forget the queue
    count = 0;
    return;
  }
  char err[32];
  bool ok = send(m.title, m.body, m.urgent, err, sizeof(err));
  if (ok || ++m.tries >= MAX_TRIES) {
    if (!ok) Serial.printf("ntfy: gave up (%s)\n", err);
    head = (head + 1) % OUTBOX_LEN;
    count--;
  } else {
    m.dueMs = millis() + RETRY_MS[m.tries - 1];
  }
}

bool send(const char* title, const char* body, bool urgent, char* err, size_t errLen) {
  char server[64], topic[64];
  {
    app::Guard g;
    strlcpy(server, app::notifyServer(), sizeof(server));
    strlcpy(topic, app::notifyTopic(), sizeof(topic));
  }
  if (!topic[0]) {
    snprintf(err, errLen, "No topic set");
    return false;
  }
  if (!WiFi.isConnected()) {
    snprintf(err, errLen, "WiFi not connected");
    return false;
  }
  // "ntfy.sh" -> https://ntfy.sh/<topic>; a full http:// or https:// address is used as is.
  String url;
  bool hasScheme = !strncmp(server, "http://", 7) || !strncmp(server, "https://", 8);
  if (!hasScheme) url = "https://";
  url += server;
  if (!url.endsWith("/")) url += "/";
  url += topic;
  bool tls = url.startsWith("https://");

  WiFiClient plain;
  WiFiClientSecure secure;
  // No certificate store on the device: the connection is encrypted but the
  // server certificate is not verified.
  secure.setInsecure();
  HTTPClient http;
  http.setConnectTimeout(NOTIFY_TIMEOUT_MS);
  http.setTimeout(NOTIFY_TIMEOUT_MS);
  bool begun = tls ? http.begin(secure, url) : http.begin(plain, url);
  if (!begun) {
    snprintf(err, errLen, "Bad server address");
    return false;
  }
  http.addHeader("Title", title);
  http.addHeader("Priority", urgent ? "high" : "default");
  http.addHeader("Tags", urgent ? "warning" : "white_check_mark");
  int code = http.POST((uint8_t*)body, strlen(body));
  http.end();
  if (code == 200) return true;
  if (code <= 0)
    snprintf(err, errLen, "Can't reach server");
  else if (code == 401 || code == 403)
    snprintf(err, errLen, "Not allowed (%d)", code);
  else if (code == 429)
    snprintf(err, errLen, "Too many messages");
  else
    snprintf(err, errLen, "HTTP %d", code);
  return false;
}

}  // namespace notify
