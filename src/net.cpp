#include "net.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <strings.h>
#include <time.h>
#include "alerts.h"
#include "app.h"
#include "notify.h"
#include "parse.h"

namespace net {
namespace {

volatile uint8_t reason = 0;
bool managed = false;  // keep the saved network joined
uint32_t lastBeginMs = 0;

ServerData pollScratch;  // poller task only
ServerData testScratch;  // UI task only

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
    reason = info.wifi_sta_disconnected.reason;
  else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
    reason = 0;
}

void beginSaved() {
  WiFi.disconnect(false, false);
  WiFi.begin(app::wifiSsid(), app::wifiPass());
  applyTxPower();
  lastBeginMs = millis();
}

const char* httpError(int code) {
  switch (code) {
    case HTTPC_ERROR_CONNECTION_REFUSED: return "Can't connect";
    case HTTPC_ERROR_READ_TIMEOUT: return "Timed out";
    case HTTPC_ERROR_CONNECTION_LOST: return "Connection lost";
    case HTTPC_ERROR_NO_HTTP_SERVER: return "Not an HTTP server";
    default: return "Network error";
  }
}

// Host name -> IP. "name.local" is looked up with mDNS, anything else with DNS.
bool resolve(const char* host, IPAddress& ip) {
  if (ip.fromString(host)) return true;  // typed an IP into the host field
  size_t len = strlen(host);
  if (len > 6 && strcasecmp(host + len - 6, ".local") == 0) {
    static bool mdnsStarted = false;
    if (!mdnsStarted) mdnsStarted = MDNS.begin(DEVICE_HOSTNAME);
    char name[64];
    strlcpy(name, host, min(sizeof(name), len - 6 + 1));
    ip = MDNS.queryHost(name, 2000);
    return ip != IPAddress((uint32_t)0);
  }
  return WiFi.hostByName(host, ip) == 1 && ip != IPAddress((uint32_t)0);
}

// Resolves the server address and builds "http://a.b.c.d:port<path>".
bool agentUrl(const ServerConfig& c, const char* path, char* url, size_t n, char* err, size_t errLen) {
  IPAddress ip(c.ip[0], c.ip[1], c.ip[2], c.ip[3]);
  if (c.host[0] && !resolve(c.host, ip)) {
    snprintf(err, errLen, "Host not found");
    return false;
  }
  snprintf(url, n, "http://%u.%u.%u.%u:%u%s", ip[0], ip[1], ip[2], ip[3], c.port, path);
  return true;
}

// GET /api/v1/summary and parse it into `out`.
bool fetch(const ServerConfig& c, ServerData& out, int maxContainers, char* err, size_t errLen) {
  char path[32], url[80];
  snprintf(path, sizeof(path), "/api/v1/summary?max=%d", maxContainers);
  if (!agentUrl(c, path, url, sizeof(url), err, errLen)) return false;
  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(HTTP_CONNECT_TIMEOUT_MS);
  http.setTimeout(HTTP_READ_TIMEOUT_MS);
  http.useHTTP10(true);  // plain body, no chunked encoding: parse straight from the socket
  http.setReuse(false);
  if (!http.begin(client, url)) {
    snprintf(err, errLen, "Bad address");
    return false;
  }
  if (c.token[0]) {
    String auth = "Bearer ";
    auth += c.token;
    http.addHeader("Authorization", auth);
  }
  int code = http.GET();
  if (code <= 0) {
    snprintf(err, errLen, "%s", httpError(code));
    http.end();
    return false;
  }
  if (code != 200) {
    if (code == 401)
      snprintf(err, errLen, "Wrong token (401)");
    else if (code == 503)
      snprintf(err, errLen, "Agent starting");
    else
      snprintf(err, errLen, "HTTP %d", code);
    http.end();
    return false;
  }
  JsonDocument doc;
  DeserializationError jerr = deserializeJson(doc, http.getStream());
  http.end();
  if (jerr) {
    snprintf(err, errLen, jerr == DeserializationError::NoMemory ? "Out of memory" : "Bad reply (%s)", jerr.c_str());
    return false;
  }
  return parseSummary(doc.as<JsonVariantConst>(), out, err, errLen);
}

// One website check: GET the URL, any answer below 400 counts as up.
bool checkSite(const char* url, int16_t& code, uint16_t& ms, char* err, size_t errLen) {
  code = 0;
  ms = 0;
  bool tls = !strncmp(url, "https://", 8);
  WiFiClient plain;
  WiFiClientSecure secure;
  secure.setInsecure();  // no certificate store: checks that the site answers, not who it is
  HTTPClient http;
  http.setConnectTimeout(SITE_TIMEOUT_MS);
  http.setTimeout(SITE_TIMEOUT_MS);
  http.setReuse(false);
  http.setUserAgent("ServerTracker/" FW_VERSION);
  uint32_t t0 = millis();
  bool begun = tls ? http.begin(secure, url) : http.begin(plain, url);
  if (!begun) {
    snprintf(err, errLen, "Bad URL");
    return false;
  }
  int r = http.GET();
  uint32_t took = millis() - t0;
  http.end();
  ms = took > 65000 ? 65000 : took;
  if (r <= 0) {
    if (r == HTTPC_ERROR_CONNECTION_REFUSED && !WiFi.isConnected()) snprintf(err, errLen, "No WiFi");
    else snprintf(err, errLen, "%s", r == HTTPC_ERROR_CONNECTION_REFUSED ? "No answer" : httpError(r));
    return false;
  }
  code = r;
  if (r >= 400) {
    snprintf(err, errLen, "HTTP %d", r);
    return false;
  }
  err[0] = '\0';
  return true;
}

void pushHistory(ServerState& s, bool ok) {
  History& h = s.hist;
  uint32_t now = millis();
  if (h.count && now - h.lastMs < HISTORY_STEP_MS) return;
  if (!ok && s.online) return;  // one failed poll: wait and see
  h.lastMs = now;
  if (ok) {
    const ServerData& d = s.data;
    h.cpu[h.head] = (uint8_t)constrain((int)(d.cpu + 0.5f), 0, 100);
    h.ram[h.head] = d.memTotalMB ? (uint8_t)(100ULL * d.memUsedMB / d.memTotalMB) : 0;
    uint32_t kb = (d.rxBps + d.txBps) / 1024;
    h.net[h.head] = kb > 65534 ? 65534 : kb;
    float g = -1;
    for (int i = 0; i < d.nGpus; i++) g = max(g, d.gpus[i].util);
    h.gpu[h.head] = g < 0 ? HIST_GAP : (uint8_t)constrain((int)(g + 0.5f), 0, 100);
  } else {
    h.cpu[h.head] = h.ram[h.head] = h.gpu[h.head] = HIST_GAP;
    h.net[h.head] = HIST_GAP16;
  }
  h.head = (h.head + 1) % HISTORY_LEN;
  if (h.count < HISTORY_LEN) h.count++;
}

void pushSiteHistory(SiteState& s) {
  uint32_t now = millis();
  if (s.count && now - s.histMs < HISTORY_STEP_MS) return;
  s.histMs = now;
  s.hist[s.head] = s.up ? s.ms : HIST_GAP16;
  s.head = (s.head + 1) % HISTORY_LEN;
  if (s.count < HISTORY_LEN) s.count++;
}

// Most overdue website, or false.
bool pickSite(SiteConfig& out) {
  uint32_t now = millis();
  int best = -1;
  int32_t bestOverdue = 0;
  app::Guard g;
  for (int i = 0; i < app::siteCount; i++) {
    SiteState* s = app::siteStateFor(app::sites[i].uid);
    if (!s) continue;
    int32_t overdue;
    if (s->forceRefresh || s->lastTryMs == 0) {
      overdue = INT32_MAX;
    } else {
      uint32_t interval = app::sites[i].uid == app::focusSiteUid ? SITE_FOCUS_MS : SITE_CHECK_MS;
      overdue = (int32_t)(now - s->lastTryMs - interval);
    }
    if (overdue >= 0 && (best < 0 || overdue > bestOverdue)) {
      best = i;
      bestOverdue = overdue;
    }
  }
  if (best < 0) return false;
  out = app::sites[best];
  SiteState* s = app::siteStateFor(out.uid);
  s->checking = true;
  s->forceRefresh = false;
  return true;
}

void runSiteCheck(const SiteConfig& cfg) {
  int16_t code;
  uint16_t ms;
  char err[24] = "";
  bool ok = checkSite(cfg.url, code, ms, err, sizeof(err));
  app::Guard g;
  SiteState* s = app::siteStateFor(cfg.uid);
  int i = app::siteIndexOf(cfg.uid);
  if (!s) return;
  s->checking = false;
  if (i < 0 || strcmp(app::sites[i].url, cfg.url)) return;  // edited or removed meanwhile
  s->lastTryMs = millis();
  if (!s->lastTryMs) s->lastTryMs = 1;
  s->code = code;
  s->ms = ms;
  strlcpy(s->err, err, sizeof(s->err));
  bool wasUp = s->up;
  if (ok) {
    s->failures = 0;
    s->up = true;
    s->lastOkMs = s->lastTryMs;
  } else {
    if (s->failures < 255) s->failures++;
    if (!s->hasData || s->failures >= SITE_DOWN_AFTER_FAILURES) s->up = false;
  }
  if (!s->hasData || wasUp != s->up) s->changedMs = s->lastTryMs;
  s->hasData = true;
  pushSiteHistory(*s);
  alerts::evaluateSite(app::sites[i], *s);
}

// Picks the most overdue server: the one on screen every refresh period,
// the others every background period, a forced one immediately.
bool pickNext(ServerConfig& out) {
  uint32_t now = millis();
  int best = -1;
  int32_t bestOverdue = 0;
  app::Guard g;
  for (int i = 0; i < app::serverCount; i++) {
    ServerState* s = app::stateFor(app::servers[i].uid);
    if (!s) continue;
    int32_t overdue;
    if (s->forceRefresh || s->lastTryMs == 0) {
      overdue = INT32_MAX;
    } else {
      uint32_t interval = app::servers[i].uid == app::focusUid ? app::refreshMs() : app::backgroundMs();
      overdue = (int32_t)(now - s->lastTryMs - interval);
    }
    if (overdue >= 0 && (best < 0 || overdue > bestOverdue)) {
      best = i;
      bestOverdue = overdue;
    }
  }
  if (best < 0) return false;
  out = app::servers[best];
  ServerState* s = app::stateFor(out.uid);
  s->polling = true;
  s->forceRefresh = false;
  return true;
}

void pollTask(void*) {
  for (;;) {
    if (!WiFi.isConnected()) {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    notify::process();
    ServerConfig cfg;
    if (!pickNext(cfg)) {
      SiteConfig site;
      if (pickSite(site))
        runSiteCheck(site);
      else
        vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    char err[32] = "";
    bool ok = fetch(cfg, pollScratch, MAX_CONTAINERS, err, sizeof(err));
    {
      app::Guard g;
      ServerState* s = app::stateFor(cfg.uid);
      // The server may have been edited or removed while we were waiting.
      int i = app::indexOf(cfg.uid);
      bool same = s && i >= 0 && app::sameEndpoint(app::servers[i], cfg);
      if (s && same) {
        s->polling = false;
        s->lastTryMs = millis();
        if (s->lastTryMs == 0) s->lastTryMs = 1;
        if (ok) {
          memcpy(&s->data, &pollScratch, sizeof(ServerData));
          s->hasData = true;
          s->online = true;
          s->failures = 0;
          s->lastOkMs = s->lastTryMs;
          s->err[0] = '\0';
        } else {
          if (s->failures < 255) s->failures++;
          strlcpy(s->err, err, sizeof(s->err));
          if (!s->hasData || s->failures >= OFFLINE_AFTER_FAILURES) s->online = false;
        }
        pushHistory(*s, ok);
        alerts::evaluateServer(app::servers[i], *s);
      } else if (s) {
        s->polling = false;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

}  // namespace

void begin() {
  WiFi.onEvent(onWifiEvent);
  WiFi.setHostname(DEVICE_HOSTNAME);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // lower latency; the tracker runs on USB power
  WiFi.setAutoReconnect(true);
  applyTxPower();
  applyTimezone();
  if (app::hasWifi()) connectSaved();
  // HTTPS (website checks, phone alerts) needs a bigger stack than plain HTTP.
  xTaskCreate(pollTask, "poller", 16384, nullptr, 1, nullptr);
}

void loop() {
  // The core retries on its own, but not after every kind of failure (router
  // rebooted, wrong channel...). Start over every 15 s while disconnected.
  if (managed && !WiFi.isConnected() && millis() - lastBeginMs > 15000) beginSaved();
}

void connectSaved() {
  if (!app::hasWifi()) return;
  managed = true;
  reason = 0;
  beginSaved();
}

void connect(const char* ssid, const char* pass) {
  managed = false;
  reason = 0;
  WiFi.disconnect(false, false);
  delay(50);
  WiFi.begin(ssid, pass[0] ? pass : nullptr);
  applyTxPower();
}

void release() {
  managed = false;
  WiFi.disconnect(false, false);
}

void keepConnected() {
  managed = true;
  lastBeginMs = millis();
}

bool connected() { return WiFi.isConnected(); }
bool reconnecting() { return managed && !WiFi.isConnected(); }
int8_t rssi() { return WiFi.isConnected() ? WiFi.RSSI() : 0; }
uint8_t lastReason() { return reason; }

const char* reasonText(uint8_t r) {
  switch (r) {
    case 0: return "";
    case 2:    // AUTH_EXPIRE
    case 15:   // 4WAY_HANDSHAKE_TIMEOUT
    case 202:  // AUTH_FAIL
    case 204:  // HANDSHAKE_TIMEOUT
      return "Wrong password?";
    case 201:  // NO_AP_FOUND
    case 210:
    case 211:
    case 212:
      return "Network not found";
    case 200: return "Signal lost";
    case 205: return "Connection failed";
    case 8: return "";  // ASSOC_LEAVE: our own disconnect before a new attempt
    default: return "WiFi error";
  }
}

void applyTxPower() { WiFi.setTxPower((wifi_power_t)opts::TX_POWER[app::settings.txIdx]); }

bool testServer(const ServerConfig& c, char* msg, size_t len) {
  if (!WiFi.isConnected()) {
    snprintf(msg, len, "WiFi not connected");
    return false;
  }
  char err[32];
  if (!fetch(c, testScratch, 0, err, sizeof(err))) {
    snprintf(msg, len, "%s", err);
    return false;
  }
  const ServerData& d = testScratch;
  if (d.dockerOk)
    snprintf(msg, len, "%s\n%u/%u containers up", d.host, d.cRunning, d.cTotal);
  else
    snprintf(msg, len, "%s\nDocker: %s", d.host, d.dockerErr[0] ? d.dockerErr : "n/a");
  return true;
}

bool testSite(const SiteConfig& c, char* msg, size_t len) {
  if (!WiFi.isConnected()) {
    snprintf(msg, len, "WiFi not connected");
    return false;
  }
  int16_t code;
  uint16_t ms;
  char err[24];
  bool ok = checkSite(c.url, code, ms, err, sizeof(err));
  if (ok)
    snprintf(msg, len, "Up: HTTP %d\n%u ms", code, ms);
  else
    snprintf(msg, len, "%s", err);
  return ok;
}

bool containerAction(const ServerConfig& c, const char* container, const char* action, char* msg, size_t len) {
  if (!WiFi.isConnected()) {
    snprintf(msg, len, "WiFi not connected");
    return false;
  }
  char path[96], url[160], err[32];
  snprintf(path, sizeof(path), "/api/v1/containers/%s/%s", container, action);
  if (!agentUrl(c, path, url, sizeof(url), err, sizeof(err))) {
    snprintf(msg, len, "%s", err);
    return false;
  }
  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(HTTP_CONNECT_TIMEOUT_MS);
  http.setTimeout(25000);  // "docker stop" waits up to 10 s for the container
  http.setReuse(false);
  if (!http.begin(client, url)) {
    snprintf(msg, len, "Bad address");
    return false;
  }
  if (c.token[0]) {
    String auth = "Bearer ";
    auth += c.token;
    http.addHeader("Authorization", auth);
  }
  int code = http.POST((uint8_t*)"", 0);
  String body = code > 0 ? http.getString() : String();
  http.end();
  if (code == 200) return true;
  if (code <= 0) snprintf(msg, len, "%s", httpError(code));
  else if (code == 401) snprintf(msg, len, "Wrong token (401)");
  else if (code == 403) snprintf(msg, len, "Control is off on the agent");
  else if (code == 404) snprintf(msg, len, "Not found (old agent?)");
  else {
    JsonDocument doc;
    const char* e = nullptr;
    if (!deserializeJson(doc, body)) e = doc["error"] | (const char*)nullptr;
    if (e) snprintf(msg, len, "%.60s", e);
    else snprintf(msg, len, "HTTP %d", code);
  }
  return false;
}

void applyTimezone() {
  configTime(app::tzOffsetS(), 0, "pool.ntp.org", "time.cloudflare.com", "time.google.com");
}

bool timeValid() { return time(nullptr) > 1700000000; }  // synced at least once

}  // namespace net
