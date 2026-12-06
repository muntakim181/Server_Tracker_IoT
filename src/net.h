#pragma once
#include <stddef.h>
#include <stdint.h>
#include "model.h"

namespace net {

void begin();  // WiFi events + poller task; connects if WiFi is saved
void loop();   // call from loop(): reconnect watchdog

void connectSaved();                              // (re)join the saved network and keep it joined
void connect(const char* ssid, const char* pass);  // one attempt, used by the setup screen
void release();                                    // stop the watchdog and disconnect (before scanning)
void keepConnected();                              // adopt the current connection (just saved) and keep it joined

bool connected();
bool reconnecting();  // saved network, not connected yet
int8_t rssi();
uint8_t lastReason();
const char* reasonText(uint8_t reason);
void applyTxPower();

// Blocking request used by "Test connection" in the server editor.
bool testServer(const ServerConfig& c, char* msg, size_t len);
// Blocking check used by "Test" in the website editor.
bool testSite(const SiteConfig& c, char* msg, size_t len);
// Asks the agent to start / stop / restart a container (blocking, up to ~25 s).
bool containerAction(const ServerConfig& c, const char* container, const char* action, char* msg, size_t len);

// Clock: internet time (NTP) in the chosen time zone.
void applyTimezone();
bool timeValid();

}  // namespace net
