#pragma once
#include "Arduino.h"
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED (-2)
enum wifi_auth_mode_t { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3 };
struct IPAddress {
  uint8_t b[4];
  uint8_t operator[](int i) const { return b[i]; }
  String toString() const { char s[16]; snprintf(s, 16, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]); return String(s); }
};
struct FakeNet { const char* ssid; int8_t rssi; bool secure; };
extern bool g_wifiConnected;
extern int g_scanCount;
extern FakeNet g_scan[];
struct WiFiClass {
  bool isConnected() { return g_wifiConnected; }
  IPAddress localIP() { return IPAddress{{192, 168, 1, 57}}; }
  String SSID() { return String("HomeNet-5G"); }
  String SSID(int i) { return String(g_scan[i].ssid); }
  int8_t RSSI() { return -58; }
  int8_t RSSI(int i) { return g_scan[i].rssi; }
  wifi_auth_mode_t encryptionType(int i) { return g_scan[i].secure ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN; }
  int32_t channel() { return 6; }
  String macAddress() { return String("34:85:18:AB:CD:EF"); }
  int16_t scanNetworks(bool = false) { return WIFI_SCAN_RUNNING; }
  int16_t scanComplete() { return g_scanCount; }
  void scanDelete() {}
  bool disconnect(bool = false, bool = false) { return true; }
  void begin(const char*, const char* = nullptr) {}
};
extern WiFiClass WiFi;
