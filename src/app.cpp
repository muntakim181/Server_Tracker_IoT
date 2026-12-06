#include "app.h"
#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>
#include <strings.h>

namespace opts {
const uint8_t REFRESH_S[] = {2, 3, 5, 10, 30};
const uint8_t REFRESH_N = sizeof(REFRESH_S) / sizeof(REFRESH_S[0]);
const uint8_t CONTRAST[] = {1, 60, 160, 255};
const char* const CONTRAST_LABEL[] = {"Low", "Medium", "High", "Max"};
const uint8_t CONTRAST_N = sizeof(CONTRAST);
const uint16_t SLEEP_S[] = {0, 30, 60, 300, 900, 1800};
const char* const SLEEP_LABEL[] = {"Never", "30s", "1 min", "5 min", "15 min", "30 min"};
const uint8_t SLEEP_N = sizeof(SLEEP_S) / sizeof(SLEEP_S[0]);
// 8.5 dBm first: many ESP32-C3 Super Mini boards cannot connect at full power.
const int8_t TX_POWER[] = {34, 44, 60, 78};
const char* const TX_LABEL[] = {"8.5dBm", "11dBm", "15dBm", "19.5dBm"};
const uint8_t TX_N = sizeof(TX_POWER);
const uint16_t CLOCK_S[] = {0, 60, 300, 900};
const char* const CLOCK_LABEL[] = {"Off", "1 min", "5 min", "15 min"};
const uint8_t CLOCK_N = sizeof(CLOCK_S) / sizeof(CLOCK_S[0]);
const int16_t TZ_MIN[] = {-720, -660, -600, -570, -540, -480, -420, -360, -300, -240, -210, -180, -120,
                          -60,  0,    60,   120,  180,  210,  240,  270,  300,  330,  345,  360,  390,
                          420,  480,  525,  540,  570,  600,  630,  660,  720,  765,  780,  840};
const uint8_t TZ_N = sizeof(TZ_MIN) / sizeof(TZ_MIN[0]);
const uint8_t LIMIT[] = {0, 80, 90, 95};
const char* const LIMIT_LABEL[] = {"Off", "80%", "90%", "95%"};
const uint8_t LIMIT_N = sizeof(LIMIT);
const uint8_t GPU_TEMP[] = {0, 80, 85, 90};
const char* const GPU_TEMP_LABEL[] = {"Off", "80C", "85C", "90C"};
const uint8_t GPU_TEMP_N = sizeof(GPU_TEMP);

void tzLabel(uint8_t idx, char* out, size_t n) {
  int m = TZ_MIN[idx < TZ_N ? idx : 0];
  int a = m < 0 ? -m : m;
  if (a % 60)
    snprintf(out, n, "UTC%c%d:%02d", m < 0 ? '-' : '+', a / 60, a % 60);
  else if (m)
    snprintf(out, n, "UTC%c%d", m < 0 ? '-' : '+', a / 60);
  else
    snprintf(out, n, "UTC");
}
}  // namespace opts

namespace app {

ServerConfig servers[MAX_SERVERS];
uint8_t serverCount = 0;
SiteConfig sites[MAX_SITES];
uint8_t siteCount = 0;
Settings settings;
volatile uint32_t focusUid = 0;
volatile uint32_t focusSiteUid = 0;

namespace {

const uint8_t SETTINGS_VERSION = 2;
const size_t SETTINGS_V1_SIZE = 5;
const uint8_t TZ_DEFAULT = 24;  // UTC+6
const Settings DEFAULT_SETTINGS = {
    SETTINGS_VERSION,
    1 /*3s*/, 2 /*High*/, 0 /*Never*/, 0 /*8.5dBm*/,
    2 /*clock after 5 min*/, TZ_DEFAULT, 0 /*24h*/,
    1 /*alerts on*/, 1 /*offline*/, 2, 2, 2 /*CPU/RAM/disk 90%*/, 1 /*containers*/, 1 /*websites*/, 1 /*beep*/,
    0 /*phone alerts off*/, 1 /*recovered too*/,
    0 /*wireless update off*/,
    2 /*GPU 85C*/,
};
const size_t SETTINGS_V2_MIN = offsetof(Settings, gpuTempIdx);  // firmware 1.3 save

ServerState states[MAX_SERVERS];  // slots keyed by uid, independent of display order
SiteState siteStates[MAX_SITES];
SemaphoreHandle_t mutex;
Preferences prefs;
char ssid[33];
char pass[65];
char ntfyServer[64];
char ntfyTopic[64];
char otaPw[33];

bool validSettings(const Settings& s) {
  return s.refreshIdx < opts::REFRESH_N && s.contrastIdx < opts::CONTRAST_N && s.sleepIdx < opts::SLEEP_N &&
         s.txIdx < opts::TX_N && s.clockIdx < opts::CLOCK_N && s.tzIdx < opts::TZ_N && s.cpuIdx < opts::LIMIT_N &&
         s.ramIdx < opts::LIMIT_N && s.diskIdx < opts::LIMIT_N && s.gpuTempIdx < opts::GPU_TEMP_N;
}

void saveSites() {
  prefs.putUChar("site_n", siteCount);
  if (siteCount)
    prefs.putBytes("site", sites, sizeof(SiteConfig) * siteCount);
  else
    prefs.remove("site");
}

void resetSiteState(SiteState& s, uint32_t uid) {
  memset(&s, 0, sizeof(s));
  s.uid = uid;
}

void saveServers() {
  prefs.putUChar("srv_n", serverCount);
  if (serverCount)
    prefs.putBytes("srv", servers, sizeof(ServerConfig) * serverCount);
  else
    prefs.remove("srv");
}

void resetState(ServerState& s, uint32_t uid) {
  memset(&s, 0, sizeof(s));
  s.uid = uid;
}

}  // namespace

void begin() {
  mutex = xSemaphoreCreateMutex();
  prefs.begin("tracker", false);

  settings = DEFAULT_SETTINGS;
  size_t setLen = prefs.getBytesLength("set");
  if (setLen >= SETTINGS_V2_MIN && setLen <= sizeof(Settings)) {
    Settings s = DEFAULT_SETTINGS;  // fields a shorter (older) save lacks keep their defaults
    prefs.getBytes("set", &s, setLen);
    if (s.version == SETTINGS_VERSION && validSettings(s)) settings = s;
    if (setLen < sizeof(Settings)) saveSettings();
  } else if (setLen == SETTINGS_V1_SIZE) {  // firmware 1.0-1.2: keep refresh, brightness, screen off, WiFi power
    uint8_t old[SETTINGS_V1_SIZE];
    prefs.getBytes("set", old, sizeof(old));
    Settings s = DEFAULT_SETTINGS;
    s.refreshIdx = old[1];
    s.contrastIdx = old[2];
    s.sleepIdx = old[3];
    s.txIdx = old[4];
    if (old[0] == 1 && validSettings(s)) settings = s;
    saveSettings();
  }

  serverCount = 0;
  uint8_t n = prefs.getUChar("srv_n", 0);
  if (n > MAX_SERVERS) n = MAX_SERVERS;
  size_t stored = n ? prefs.getBytesLength("srv") : 0;
  if (n && stored == sizeof(ServerConfig) * n) {
    prefs.getBytes("srv", servers, sizeof(ServerConfig) * n);
    serverCount = n;
  } else if (n && stored == SERVER_CONFIG_V1_SIZE * n) {  // saved by 1.0.0: no host field yet
    static uint8_t old[SERVER_CONFIG_V1_SIZE * MAX_SERVERS];
    prefs.getBytes("srv", old, stored);
    for (uint8_t i = 0; i < n; i++) {
      memset(&servers[i], 0, sizeof(ServerConfig));
      memcpy(&servers[i], old + i * SERVER_CONFIG_V1_SIZE, SERVER_CONFIG_V1_SIZE);
    }
    serverCount = n;
    saveServers();
  }
  for (uint8_t i = 0; i < serverCount; i++) servers[i].host[sizeof(servers[i].host) - 1] = '\0';
  for (uint8_t i = 0; i < MAX_SERVERS; i++) resetState(states[i], i < serverCount ? servers[i].uid : 0);

  siteCount = 0;
  uint8_t ns = prefs.getUChar("site_n", 0);
  if (ns > MAX_SITES) ns = MAX_SITES;
  if (ns && prefs.getBytesLength("site") == sizeof(SiteConfig) * ns) {
    prefs.getBytes("site", sites, sizeof(SiteConfig) * ns);
    siteCount = ns;
  }
  for (uint8_t i = 0; i < siteCount; i++) {
    sites[i].name[sizeof(sites[i].name) - 1] = '\0';
    sites[i].url[sizeof(sites[i].url) - 1] = '\0';
  }
  for (uint8_t i = 0; i < MAX_SITES; i++) resetSiteState(siteStates[i], i < siteCount ? sites[i].uid : 0);

  strlcpy(ssid, prefs.getString("ssid", "").c_str(), sizeof(ssid));
  strlcpy(pass, prefs.getString("pass", "").c_str(), sizeof(pass));
  strlcpy(ntfyServer, prefs.getString("ntfy_srv", "ntfy.sh").c_str(), sizeof(ntfyServer));
  strlcpy(ntfyTopic, prefs.getString("ntfy_top", "").c_str(), sizeof(ntfyTopic));
  strlcpy(otaPw, prefs.getString("ota_pw", "").c_str(), sizeof(otaPw));
}

void lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
void unlock() { xSemaphoreGive(mutex); }

ServerState* stateFor(uint32_t uid) {
  if (!uid) return nullptr;
  for (auto& s : states)
    if (s.uid == uid) return &s;
  return nullptr;
}

SiteState* siteStateFor(uint32_t uid) {
  if (!uid) return nullptr;
  for (auto& s : siteStates)
    if (s.uid == uid) return &s;
  return nullptr;
}

const char* siteName(const SiteConfig& c, char* buf, size_t len) {
  if (c.name[0]) return c.name;
  const char* p = strstr(c.url, "://");
  p = p ? p + 3 : c.url;
  size_t n = strcspn(p, "/:?#");
  if (n >= len) n = len - 1;
  memcpy(buf, p, n);
  buf[n] = '\0';
  return buf;
}

const char* displayName(const ServerConfig& c, char* buf, size_t len) {
  if (c.name[0]) return c.name;
  ServerState* s = stateFor(c.uid);
  if (s && s->hasData && s->data.host[0]) return s->data.host;
  if (c.host[0]) return c.host;
  snprintf(buf, len, "%u.%u.%u.%u", c.ip[0], c.ip[1], c.ip[2], c.ip[3]);
  return buf;
}

void formatAddress(const ServerConfig& c, char* buf, size_t len) {
  if (c.host[0])
    snprintf(buf, len, "%s:%u", c.host, c.port);
  else
    snprintf(buf, len, "%u.%u.%u.%u:%u", c.ip[0], c.ip[1], c.ip[2], c.ip[3], c.port);
}

bool sameEndpoint(const ServerConfig& a, const ServerConfig& b) {
  if (a.port != b.port || strcmp(a.token, b.token)) return false;
  if (a.host[0] || b.host[0]) return strcasecmp(a.host, b.host) == 0;
  return memcmp(a.ip, b.ip, 4) == 0;
}

int indexOf(uint32_t uid) {
  for (int i = 0; i < serverCount; i++)
    if (servers[i].uid == uid) return i;
  return -1;
}

bool addServer(ServerConfig& c) {
  if (serverCount >= MAX_SERVERS) return false;
  uint32_t maxUid = 0;
  for (int i = 0; i < serverCount; i++) maxUid = max(maxUid, servers[i].uid);
  c.uid = maxUid + 1;
  Guard g;
  for (auto& s : states) {
    if (s.uid == 0) {
      resetState(s, c.uid);
      break;
    }
  }
  servers[serverCount++] = c;
  saveServers();
  return true;
}

void updateServer(const ServerConfig& c) {
  int i = indexOf(c.uid);
  if (i < 0) return;
  Guard g;
  ServerConfig& old = servers[i];
  bool endpointChanged = !sameEndpoint(old, c);
  old = c;
  if (endpointChanged) {
    ServerState* s = stateFor(c.uid);
    if (s) resetState(*s, c.uid);
  }
  saveServers();
}

void removeServer(uint32_t uid) {
  int i = indexOf(uid);
  if (i < 0) return;
  Guard g;
  ServerState* s = stateFor(uid);
  if (s) resetState(*s, 0);
  memmove(&servers[i], &servers[i + 1], sizeof(ServerConfig) * (serverCount - i - 1));
  serverCount--;
  if (focusUid == uid) focusUid = 0;
  saveServers();
}

void moveServer(int index, int delta) {
  int j = index + delta;
  if (index < 0 || index >= serverCount || j < 0 || j >= serverCount) return;
  Guard g;
  ServerConfig tmp = servers[index];
  servers[index] = servers[j];
  servers[j] = tmp;
  saveServers();
}

bool isDuplicate(const ServerConfig& c) {
  for (int i = 0; i < serverCount; i++)
    if (servers[i].uid != c.uid && servers[i].port == c.port &&
        (c.host[0] ? strcasecmp(servers[i].host, c.host) == 0 : !servers[i].host[0] && !memcmp(servers[i].ip, c.ip, 4)))
      return true;
  return false;
}

void requestRefresh(uint32_t uid) {
  Guard g;
  ServerState* s = stateFor(uid);
  if (s) s->forceRefresh = true;
}

int siteIndexOf(uint32_t uid) {
  for (int i = 0; i < siteCount; i++)
    if (sites[i].uid == uid) return i;
  return -1;
}

bool addSite(SiteConfig& c) {
  if (siteCount >= MAX_SITES) return false;
  uint32_t maxUid = 0;
  for (int i = 0; i < siteCount; i++) maxUid = max(maxUid, sites[i].uid);
  c.uid = maxUid + 1;
  Guard g;
  for (auto& s : siteStates) {
    if (s.uid == 0) {
      resetSiteState(s, c.uid);
      break;
    }
  }
  sites[siteCount++] = c;
  saveSites();
  return true;
}

void updateSite(const SiteConfig& c) {
  int i = siteIndexOf(c.uid);
  if (i < 0) return;
  Guard g;
  bool urlChanged = strcmp(sites[i].url, c.url) != 0;
  sites[i] = c;
  if (urlChanged) {
    SiteState* s = siteStateFor(c.uid);
    if (s) resetSiteState(*s, c.uid);
  }
  saveSites();
}

void removeSite(uint32_t uid) {
  int i = siteIndexOf(uid);
  if (i < 0) return;
  Guard g;
  SiteState* s = siteStateFor(uid);
  if (s) resetSiteState(*s, 0);
  memmove(&sites[i], &sites[i + 1], sizeof(SiteConfig) * (siteCount - i - 1));
  siteCount--;
  if (focusSiteUid == uid) focusSiteUid = 0;
  saveSites();
}

void requestSiteRefresh(uint32_t uid) {
  Guard g;
  SiteState* s = siteStateFor(uid);
  if (s) s->forceRefresh = true;
}

uint32_t refreshMs() { return opts::REFRESH_S[settings.refreshIdx] * 1000UL; }
uint32_t backgroundMs() { return max<uint32_t>(BACKGROUND_POLL_MIN_MS, refreshMs() * 3); }
uint32_t sleepMs() { return opts::SLEEP_S[settings.sleepIdx] * 1000UL; }
uint32_t clockMs() { return opts::CLOCK_S[settings.clockIdx] * 1000UL; }
int32_t tzOffsetS() { return opts::TZ_MIN[settings.tzIdx] * 60L; }

bool hasWifi() { return ssid[0] != '\0'; }
const char* wifiSsid() { return ssid; }
const char* wifiPass() { return pass; }

void saveWifi(const char* newSsid, const char* newPass) {
  strlcpy(ssid, newSsid, sizeof(ssid));
  strlcpy(pass, newPass, sizeof(pass));
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
}

void saveSettings() { prefs.putBytes("set", &settings, sizeof(settings)); }

const char* notifyServer() { return ntfyServer; }
const char* notifyTopic() { return ntfyTopic; }

void saveNotify(const char* server, const char* topic) {
  Guard g;  // the poller reads these while sending
  strlcpy(ntfyServer, server, sizeof(ntfyServer));
  strlcpy(ntfyTopic, topic, sizeof(ntfyTopic));
  prefs.putString("ntfy_srv", ntfyServer);
  prefs.putString("ntfy_top", ntfyTopic);
}

const char* otaPassword() { return otaPw; }

void saveOtaPassword(const char* pw) {
  strlcpy(otaPw, pw, sizeof(otaPw));
  prefs.putString("ota_pw", otaPw);
}

uint32_t highScore(uint8_t game) {
  char key[8];
  snprintf(key, sizeof(key), "hs%u", game);
  return prefs.getUInt(key, 0);
}

void setHighScore(uint8_t game, uint32_t score) {
  char key[8];
  snprintf(key, sizeof(key), "hs%u", game);
  prefs.putUInt(key, score);
}

void factoryReset() {
  prefs.clear();
  prefs.end();
  delay(200);
  ESP.restart();
}

}  // namespace app
