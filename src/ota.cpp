#include "ota.h"
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>
#include "app.h"
#include "gfx.h"

namespace ota {
namespace {

bool started = false;
int lastPct = -1;
char activePw[33];  // password the listener was started with

void drawProgress(int pct, const char* line) {
  u8g2.clearBuffer();
  u8g2.setDrawColor(1);
  u8g2.setFont(FONT_M);
  gfx::centerText(18, "Wireless update");
  gfx::bar(14, 28, 100, 10, pct);
  u8g2.setFont(FONT_S);
  char s[32];
  snprintf(s, sizeof(s), "%d%%", pct);
  gfx::centerText(48, line ? line : s);
  gfx::centerText(60, "Don't unplug");
  u8g2.sendBuffer();
}

void start() {
  ArduinoOTA.setHostname(DEVICE_HOSTNAME);
  strlcpy(activePw, app::otaPassword(), sizeof(activePw));
  ArduinoOTA.setPassword(activePw);
  ArduinoOTA.onStart([]() {
    lastPct = -1;
    gfx::power(true);
    drawProgress(0, "Starting...");
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    int pct = total ? (int)(100ULL * done / total) : 0;
    if (pct / 2 != lastPct / 2) {  // redraw every 2 %
      lastPct = pct;
      drawProgress(pct, nullptr);
    }
  });
  ArduinoOTA.onEnd([]() { drawProgress(100, "Done, restarting..."); });
  ArduinoOTA.onError([](ota_error_t e) {
    const char* why = e == OTA_AUTH_ERROR      ? "Wrong password"
                      : e == OTA_BEGIN_ERROR   ? "Not enough space"
                      : e == OTA_CONNECT_ERROR ? "Connect failed"
                      : e == OTA_RECEIVE_ERROR ? "Transfer failed"
                                               : "Update failed";
    drawProgress(lastPct < 0 ? 0 : lastPct, why);
    delay(2500);
  });
  ArduinoOTA.begin();
  started = true;
  Serial.printf("Wireless update ready: %s.local / %s\n", DEVICE_HOSTNAME, WiFi.localIP().toString().c_str());
}

}  // namespace

void loop() {
  bool want = app::settings.otaOn && strlen(app::otaPassword()) >= 8 && WiFi.isConnected();
  if (want && !started) {
    start();
  } else if (started && (!app::settings.otaOn || strcmp(activePw, app::otaPassword()))) {
    ArduinoOTA.end();  // turned off, or a new password: start again next loop
    started = false;
  }
  if (started) ArduinoOTA.handle();
}

bool running() { return started; }

}  // namespace ota
