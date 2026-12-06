// Server Tracker: shows resource usage and Docker status of your servers.
// ESP32-C3 Super Mini + SH1106 128x64 OLED (I2C) + 5 buttons.
// Each server runs the agent in agent/ (see README.md).
#include <Arduino.h>
#include "alerts.h"
#include "app.h"
#include "buttons.h"
#include "gfx.h"
#include "net.h"
#include "ota.h"
#include "screens.h"
#include "ui.h"

// HTTPS (website test, phone alert test) runs on this task too: give it room.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

void setup() {
  Serial.begin(115200);
  buttons::begin();
  buzzer::begin();
  app::begin();
  gfx::begin(opts::CONTRAST[app::settings.contrastIdx]);
  gfx::splash();
  net::begin();
  delay(900);

  ui::begin(screens::home());
  screens::setupScreensaver();
  if (!app::hasWifi()) screens::openWifiSetup();  // first start: pick a network
  Serial.printf("Server Tracker %s ready, %u server(s), %u website(s)\n", FW_VERSION, app::serverCount,
                app::siteCount);
}

void loop() {
  buttons::update();
  screens::checkAlerts();
  ui::loop();
  net::loop();
  buzzer::loop();
  ota::loop();

  // Send "s" over USB serial to get a screenshot of the display (PBM image).
  if (Serial.available()) {
    if (Serial.read() == 's') u8g2.writeBufferPBM(Serial);
  }
  delay(4);  // let the poller task run
}
