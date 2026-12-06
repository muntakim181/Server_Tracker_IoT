#pragma once
#include <stddef.h>
#include <stdint.h>
#include "model.h"

// Option tables for the Settings screens.
namespace opts {
extern const uint8_t REFRESH_S[];
extern const uint8_t REFRESH_N;
extern const uint8_t CONTRAST[];
extern const char* const CONTRAST_LABEL[];
extern const uint8_t CONTRAST_N;
extern const uint16_t SLEEP_S[];
extern const char* const SLEEP_LABEL[];
extern const uint8_t SLEEP_N;
extern const int8_t TX_POWER[];  // wifi_power_t values
extern const char* const TX_LABEL[];
extern const uint8_t TX_N;
extern const uint16_t CLOCK_S[];  // clock screensaver after this long idle (0 = off)
extern const char* const CLOCK_LABEL[];
extern const uint8_t CLOCK_N;
extern const int16_t TZ_MIN[];  // time zone offsets from UTC in minutes
extern const uint8_t TZ_N;
extern const uint8_t LIMIT[];  // alert limits in percent (0 = off)
extern const char* const LIMIT_LABEL[];
extern const uint8_t LIMIT_N;
extern const uint8_t GPU_TEMP[];  // GPU temperature alert in C (0 = off)
extern const char* const GPU_TEMP_LABEL[];
extern const uint8_t GPU_TEMP_N;
void tzLabel(uint8_t idx, char* out, size_t n);  // "UTC+5:45"
}  // namespace opts

// Saved as a blob. New fields go at the end (shorter saves keep the defaults for
// the missing tail); version 1 (5 bytes) is migrated on load.
struct Settings {
  uint8_t version;
  uint8_t refreshIdx;
  uint8_t contrastIdx;
  uint8_t sleepIdx;
  uint8_t txIdx;
  // version 2
  uint8_t clockIdx;
  uint8_t tzIdx;
  uint8_t clock12h;
  uint8_t alertsOn;
  uint8_t alertOffline;
  uint8_t cpuIdx, ramIdx, diskIdx;  // LIMIT indexes
  uint8_t alertDocker;
  uint8_t alertSites;
  uint8_t beepOn;
  uint8_t notifyOn;
  uint8_t notifyRecovered;
  uint8_t otaOn;
  uint8_t gpuTempIdx;  // firmware 1.4: GPU_TEMP index
};

// Shared state. The poller task writes `ServerState`/`SiteState`; the UI task owns
// `servers[]`, `sites[]` and `settings`. Hold app::lock() while reading states.
namespace app {

extern ServerConfig servers[MAX_SERVERS];  // display order
extern uint8_t serverCount;
extern SiteConfig sites[MAX_SITES];
extern uint8_t siteCount;
extern Settings settings;
extern volatile uint32_t focusUid;      // server on screen: polled at the refresh rate
extern volatile uint32_t focusSiteUid;  // website on screen: checked more often

void begin();
void lock();
void unlock();
struct Guard {
  Guard() { lock(); }
  ~Guard() { unlock(); }
};

// Need the lock:
ServerState* stateFor(uint32_t uid);
SiteState* siteStateFor(uint32_t uid);
const char* displayName(const ServerConfig& c, char* buf, size_t len);

// No lock needed:
void formatAddress(const ServerConfig& c, char* buf, size_t len);  // "host:port" or "a.b.c.d:port"
bool sameEndpoint(const ServerConfig& a, const ServerConfig& b);   // same address, port and token
const char* siteName(const SiteConfig& c, char* buf, size_t len);   // label or host part of the URL

int indexOf(uint32_t uid);
bool addServer(ServerConfig& c);  // assigns c.uid; false if full
void updateServer(const ServerConfig& c);
void removeServer(uint32_t uid);
void moveServer(int index, int delta);
bool isDuplicate(const ServerConfig& c);  // another server already has this address and port
void requestRefresh(uint32_t uid);

int siteIndexOf(uint32_t uid);
bool addSite(SiteConfig& c);
void updateSite(const SiteConfig& c);
void removeSite(uint32_t uid);
void requestSiteRefresh(uint32_t uid);

uint32_t refreshMs();
uint32_t backgroundMs();
uint32_t sleepMs();  // 0 = never
uint32_t clockMs();  // 0 = no clock screensaver
int32_t tzOffsetS();

bool hasWifi();
const char* wifiSsid();
const char* wifiPass();
void saveWifi(const char* ssid, const char* pass);
void saveSettings();

// Phone alerts (ntfy) and wireless update.
const char* notifyServer();  // "ntfy.sh" or "http://192.168.1.5:8080"
const char* notifyTopic();
void saveNotify(const char* server, const char* topic);
const char* otaPassword();
void saveOtaPassword(const char* pw);

uint32_t highScore(uint8_t game);
void setHighScore(uint8_t game, uint32_t score);
void factoryReset();  // erases everything and restarts

}  // namespace app
