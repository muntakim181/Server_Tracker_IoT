#pragma once

#define FW_VERSION "1.4.0"

// ---- Credits (About page) ----
#define CREDIT_NAME "Muntakim Ali Rashfi"
#define CREDIT_LINKEDIN "muntakimbd"
#define CREDIT_GITHUB "muntakim181"

// ---- Wiring (see "ESP32-C3 SuperMini SH1106 Wiring.md") ----
#define PIN_I2C_SDA 8
#define PIN_I2C_SCL 9
#define PIN_BTN_UP 3
#define PIN_BTN_DOWN 4
#define PIN_BTN_LEFT 5
#define PIN_BTN_RIGHT 6
#define PIN_BTN_OK 7
// Optional buzzer for alerts: + to GPIO10, - to GND (active or passive buzzer). -1 = none.
#define PIN_BUZZER 10

// ---- Limits ----
#define MAX_SERVERS 8
#define MAX_CONTAINERS 40  // per server; the agent lists problems first
#define MAX_DISKS 4
#define MAX_GPUS 4         // per server (agent 1.2+)
#define MAX_SITES 6        // website checks
#define ALERT_LOG_LEN 12   // recent alerts kept in memory

// ---- Networking ----
#define DEFAULT_AGENT_PORT 9876
#define HTTP_CONNECT_TIMEOUT_MS 2500
#define HTTP_READ_TIMEOUT_MS 4000
#define WIFI_CONNECT_TIMEOUT_MS 20000
#define BACKGROUND_POLL_MIN_MS 10000  // servers not on screen are polled at least this far apart
#define OFFLINE_AFTER_FAILURES 2      // a known server shows offline after this many failed polls
#define SITE_CHECK_MS 60000           // website checks: how often in the background
#define SITE_FOCUS_MS 15000           // ...and while the website is on screen
#define SITE_TIMEOUT_MS 8000
#define SITE_DOWN_AFTER_FAILURES 2
#define NOTIFY_TIMEOUT_MS 8000
#define DEVICE_HOSTNAME "server-tracker"  // WiFi host name, mDNS and wireless update name

// ---- History graphs ----
#define HISTORY_LEN 100         // samples (= graph width in pixels)
#define HISTORY_STEP_MS 18000   // one sample every 18 s: about 30 minutes in total

// ---- Buttons ----
#define BTN_DEBOUNCE_MS 25
#define BTN_LONG_MS 650
#define BTN_REPEAT_DELAY_MS 420
#define BTN_REPEAT_MS 110
#define BTN_REPEAT_FAST_MS 45

// ---- Display ----
#define FRAME_MS 100  // redraw period
