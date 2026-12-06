#pragma once

// Wireless firmware update from a computer on the same network (PlatformIO
// "espota" / ArduinoOTA). Only listens when turned on in Settings and a
// password is set.
namespace ota {

void loop();     // call from loop(): starts/stops the listener and handles it
bool running();  // listening for an update

}  // namespace ota
