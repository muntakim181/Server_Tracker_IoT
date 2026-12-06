#include <Arduino.h>
#include <WiFi.h>
#include "buttons.h"
#include "net.h"
uint32_t g_millis = 1000;
EspClass ESP;
WiFiClass WiFi;
bool g_wifiConnected = true;
int g_scanCount = 5;
FakeNet g_scan[] = {{"HomeNet-5G", -48, true}, {"HomeNet", -55, true}, {"Neighbour_WiFi_With_Long_Name", -71, true}, {"CoffeeShop", -80, false}, {"HomeNet", -60, true}};

namespace buttons {
static Event q[64]; static int h = 0, t = 0;
void inject(uint8_t id, uint8_t type) { q[t++ % 64] = {id, type}; }
void begin() {}
void update() {}
bool next(Event& e) { if (h == t) return false; e = q[h++ % 64]; return true; }
bool g_held[5];
bool anyDown() { return false; }
bool isDown(Id id) { return g_held[id]; }
uint32_t g_lastAct = 0;
uint32_t lastActivityMs() { return g_lastAct; }
}
namespace net {
void begin() {}
void loop() {}
void connectSaved() {}
void connect(const char*, const char*) { g_wifiConnected = false; }
void release() {}
void keepConnected() {}
bool connected() { return g_wifiConnected; }
bool reconnecting() { return false; }
int8_t rssi() { return -58; }
uint8_t lastReason() { return 15; }
const char* reasonText(uint8_t) { return "Wrong password?"; }
void applyTxPower() {}
bool testServer(const ServerConfig&, char* msg, size_t len) { snprintf(msg, len, "docker-desktop\n5/15 containers up"); return true; }
bool testSite(const SiteConfig&, char* msg, size_t len) { snprintf(msg, len, "Up: HTTP 200\n182 ms"); return true; }
bool containerAction(const ServerConfig&, const char*, const char*, char* msg, size_t len) { snprintf(msg, len, "ok"); return true; }
void applyTimezone() {}
bool timeValid() { return true; }
}

namespace notify {
void enqueue(const char*, const char*, bool) {}
bool send(const char*, const char*, bool, char* err, size_t n) { snprintf(err, n, "ok"); return true; }
}
namespace ota { bool running() { return false; } }
