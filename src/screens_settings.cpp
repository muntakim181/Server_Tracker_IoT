// Settings, WiFi setup and the About page.
#include <Arduino.h>
#include <WiFi.h>
#include "app.h"
#include "net.h"
#include "screens.h"

namespace screens {
namespace {

using buttons::LEFT;
using buttons::OK;
using buttons::RIGHT;

void signalBars(int x, int y, int rssi) {  // 7x7, top-left
  int bars = rssi > -60 ? 4 : rssi > -70 ? 3 : rssi > -80 ? 2 : 1;
  for (int i = 0; i < 4; i++) {
    int h = 1 + i * 2;
    if (i < bars)
      u8g2.drawBox(x + i * 2, y + 7 - h, 1, h);
    else
      u8g2.drawPixel(x + i * 2, y + 6);
  }
}

void padlock(int x, int y) {  // 5x7, top-left
  u8g2.drawFrame(x + 1, y, 3, 4);
  u8g2.drawBox(x, y + 3, 5, 4);
}

}  // namespace

// ===========================================================================
class WifiConnectScreen : public Screen {
 public:
  void open(const char* s, const char* p) {
    strlcpy(ssid, s, sizeof(ssid));
    strlcpy(pass, p, sizeof(pass));
    ui::push(this);
  }

  void enter() override {
    net::connect(ssid, pass);
    startMs = millis();
    state = CONNECTING;
  }

  void tick() override {
    if (state == CONNECTING) {
      if (net::connected()) {
        state = DONE;
        doneMs = millis();
        app::saveWifi(ssid, pass);
        net::keepConnected();
      } else if (millis() - startMs > WIFI_CONNECT_TIMEOUT_MS) {
        state = FAILED;
        const char* why = net::reasonText(net::lastReason());
        strlcpy(failMsg, why[0] ? why : "Timed out", sizeof(failMsg));
        WiFi.disconnect(false, false);
      }
    } else if (state == DONE && millis() - doneMs > 1800) {
      ui::popToRoot();
    }
  }

  void event(const buttons::Event& e) override {
    if (e.type == buttons::REPEAT) return;
    if (state == DONE) return ui::popToRoot();
    if (state == FAILED && (e.id == OK || e.id == LEFT)) return ui::pop();
    if (state == CONNECTING && e.id == LEFT) {
      WiFi.disconnect(false, false);
      ui::pop();
    }
  }

  void draw() override {
    gfx::header("WiFi");
    u8g2.setFont(FONT_M);
    gfx::text(2, 24, ssid, gfx::W - 4);
    char line[32];
    switch (state) {
      case CONNECTING: {
        static const char* const dots[4] = {"", ".", "..", "..."};
        snprintf(line, sizeof(line), "Connecting%s", dots[(millis() / 300) % 4]);
        u8g2.drawStr(2, 38, line);
        u8g2.setFont(FONT_S);
        const char* why = net::reasonText(net::lastReason());
        snprintf(line, sizeof(line), "%lus %s", (unsigned long)((millis() - startMs) / 1000), why);
        u8g2.drawStr(2, 50, line);
        u8g2.drawStr(2, 61, "Left: cancel");
        break;
      }
      case DONE:
        u8g2.drawStr(2, 38, "Connected!");
        u8g2.setFont(FONT_S);
        snprintf(line, sizeof(line), "IP %s", WiFi.localIP().toString().c_str());
        u8g2.drawStr(2, 50, line);
        break;
      case FAILED:
        u8g2.drawStr(2, 38, "Could not connect");
        u8g2.setFont(FONT_S);
        u8g2.drawStr(2, 50, failMsg);
        u8g2.drawStr(2, 61, "OK: back");
        break;
    }
  }

 private:
  enum { CONNECTING, DONE, FAILED } state = CONNECTING;
  char ssid[33];
  char pass[65];
  char failMsg[32];
  uint32_t startMs = 0, doneMs = 0;
};

static WifiConnectScreen wifiConnect;

// ===========================================================================
class WifiScanScreen : public Screen {
 public:
  void enter() override {
    lv = ListView();
    startScan();
  }

  void tick() override {
    if (!scanning) return;
    int16_t r = WiFi.scanComplete();
    if (r == WIFI_SCAN_RUNNING) {
      if (millis() - scanStartMs > 15000) {
        scanning = false;
        failed = true;
      }
      return;
    }
    if (r < 0) {  // the radio was busy: try again a few times, half a second apart
      if (millis() - lastRetryMs < 500) return;
      if (retries++ < 6) {
        lastRetryMs = millis();
        WiFi.scanNetworks(true);
        return;
      }
      scanning = false;
      failed = true;
      return;
    }
    collect(r);
    WiFi.scanDelete();
    scanning = false;
    ui::redraw();
  }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, count())) return;
    if (buttons::is(e, LEFT)) {
      if (e.type == buttons::REPEAT) return;
      if (scanning) WiFi.scanDelete();
      scanning = false;
      ui::pop();
      if (!net::connected()) net::connectSaved();  // back to the saved network
      return;
    }
    if (!(buttons::is(e, OK) || buttons::is(e, RIGHT)) || e.type == buttons::REPEAT) return;
    int sel = lv.sel;
    if (sel < n) {
      const Net& w = nets[sel];
      strlcpy(chosen, w.ssid, sizeof(chosen));
      if (!w.secure) {
        wifiConnect.open(chosen, "");
      } else {
        char title[40];
        snprintf(title, sizeof(title), "Password: %.20s", chosen);
        const char* saved = strcmp(chosen, app::wifiSsid()) == 0 ? app::wifiPass() : "";
        openKeyboard(title, saved, 63, [this](const char* p) { wifiConnect.open(chosen, p); });
      }
    } else if (sel == n) {
      startScan();
    } else {
      openKeyboard("Network name (SSID)", "", 32, [this](const char* s) {
        if (!s[0]) return;
        strlcpy(chosen, s, sizeof(chosen));
        openKeyboard("Password (empty = open)", "", 63, [this](const char* p) { wifiConnect.open(chosen, p); });
      });
    }
  }

  void draw() override {
    char right[12];
    snprintf(right, sizeof(right), scanning ? "scan" : "%d found", n);
    gfx::header("Choose WiFi", right);
    lv.fix(count());
    for (int r = 0; r < gfx::ROWS; r++) {
      int i = lv.top + r;
      if (i >= count()) break;
      int by = gfx::rowBaseline(r);
      int top = gfx::ROW_TOP + r * gfx::ROW_H;
      bool sel = i == lv.sel;
      gfx::row(r, sel);
      u8g2.setFont(FONT_M);
      if (i < n) {
        const Net& w = nets[i];
        if (w.secure) padlock(2, top + 1);
        bool current = net::connected() && WiFi.SSID() == w.ssid;
        char label[40];
        snprintf(label, sizeof(label), "%s%s", current ? "*" : "", w.ssid);
        if (sel)
          gfx::marquee(10, by, label, 100, top, gfx::ROW_H);
        else
          gfx::text(10, by, label, 100);
        signalBars(114, top + 1, w.rssi);
      } else if (i == n) {
        u8g2.drawStr(10, by, scanning ? "Scanning..." : failed ? "Scan failed: retry" : "Scan again");
      } else {
        u8g2.drawStr(10, by, "Hidden network...");
      }
      gfx::rowEnd();
    }
    gfx::scrollbar(count(), lv.top, gfx::ROWS);
  }

 private:
  struct Net {
    char ssid[33];
    int8_t rssi;
    bool secure;
  };

  int count() const { return n + 2; }

  void startScan() {
    if (!net::connected()) net::release();  // stop reconnect attempts: they block scanning
    WiFi.scanDelete();
    WiFi.scanNetworks(true);
    scanning = true;
    failed = false;
    retries = 0;
    lastRetryMs = millis();
    n = 0;
    scanStartMs = millis();
  }

  void collect(int found) {
    n = 0;
    for (int i = 0; i < found; i++) {
      String s = WiFi.SSID(i);
      if (!s.length()) continue;  // hidden
      int8_t rssi = WiFi.RSSI(i);
      bool secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
      int existing = -1;
      for (int k = 0; k < n; k++)
        if (s == nets[k].ssid) existing = k;
      if (existing >= 0) {
        if (rssi <= nets[existing].rssi) continue;
        // stronger access point of the same network: remove the old entry
        memmove(&nets[existing], &nets[existing + 1], sizeof(Net) * (n - existing - 1));
        n--;
      }
      // insert sorted by signal strength
      int pos = n;
      while (pos > 0 && nets[pos - 1].rssi < rssi) pos--;
      if (pos >= MAX_NETS) continue;
      int moveCount = (n < MAX_NETS ? n : MAX_NETS - 1) - pos;
      if (moveCount > 0) memmove(&nets[pos + 1], &nets[pos], sizeof(Net) * moveCount);
      strlcpy(nets[pos].ssid, s.c_str(), sizeof(nets[pos].ssid));
      nets[pos].rssi = rssi;
      nets[pos].secure = secure;
      if (n < MAX_NETS) n++;
    }
    lv.sel = 0;
    lv.top = 0;
  }

  static const int MAX_NETS = 16;
  Net nets[MAX_NETS];
  int n = 0;
  bool scanning = false;
  bool failed = false;
  int retries = 0;
  uint32_t lastRetryMs = 0;
  uint32_t scanStartMs = 0;
  char chosen[33];
  ListView lv;
};

// ===========================================================================
class AboutScreen : public Screen {
 public:
  void enter() override { top = 0; }

  void event(const buttons::Event& e) override {
    if (buttons::is(e, LEFT) || buttons::is(e, OK)) return ui::pop();
    if (buttons::is(e, buttons::UP) && top > 0) top--;
    if (buttons::is(e, buttons::DOWN)) top++;
  }

  void draw() override {
    gfx::header("About");
    char lines[18][26];
    int n = 0;
    snprintf(lines[n++], 26, "Server Tracker v%s", FW_VERSION);
    snprintf(lines[n++], 26, "Created by");
    snprintf(lines[n++], 26, "%s", CREDIT_NAME);
    snprintf(lines[n++], 26, "LinkedIn: %s", CREDIT_LINKEDIN);
    snprintf(lines[n++], 26, "GitHub: %s", CREDIT_GITHUB);
    snprintf(lines[n++], 26, "%s", "");
    if (net::connected()) {
      snprintf(lines[n++], 26, "WiFi %.20s", WiFi.SSID().c_str());
      snprintf(lines[n++], 26, "IP %s", WiFi.localIP().toString().c_str());
      snprintf(lines[n++], 26, "Signal %d dBm  ch %ld", net::rssi(), (long)WiFi.channel());
    } else {
      snprintf(lines[n++], 26, "WiFi not connected");
      if (app::hasWifi()) snprintf(lines[n++], 26, "Saved: %.18s", app::wifiSsid());
    }
    snprintf(lines[n++], 26, "MAC %s", WiFi.macAddress().c_str());
    snprintf(lines[n++], 26, "Free memory %luK", (unsigned long)(ESP.getFreeHeap() / 1024));
    char up[16];
    gfx::fmtDuration(up, sizeof(up), millis() / 1000);
    snprintf(lines[n++], 26, "Uptime %s", up);
    snprintf(lines[n++], 26, "Servers %u of %u", app::serverCount, MAX_SERVERS);
    snprintf(lines[n++], 26, "Websites %u of %u", app::siteCount, MAX_SITES);

    int maxTop = n > gfx::LINES ? n - gfx::LINES : 0;
    if (top > maxTop) top = maxTop;
    u8g2.setFont(FONT_S);
    for (int r = 0; r < gfx::LINES && top + r < n; r++) {
      int i = top + r;
      if (i == 2) {  // the name stands out
        u8g2.drawBox(0, gfx::LINE_TOP + r * gfx::LINE_H, gfx::W, gfx::LINE_H);
        u8g2.setDrawColor(0);
        gfx::centerText(gfx::lineBaseline(r), lines[i]);
        u8g2.setDrawColor(1);
      } else {
        u8g2.drawStr(0, gfx::lineBaseline(r), lines[i]);
      }
    }
    if (n > gfx::LINES) {  // more below / above
      int trackH = gfx::H - gfx::LINE_TOP;
      int thumbH = max(4, trackH * gfx::LINES / n);
      int thumbY = gfx::LINE_TOP + (trackH - thumbH) * top / maxTop;
      u8g2.drawVLine(gfx::W - 1, thumbY, thumbH);
    }
  }

 private:
  int top = 0;
};

// ===========================================================================
class SettingsScreen : public Screen {
 public:
  void event(const buttons::Event& e) override {
    if (lv.nav(e, N)) return;
    if (buttons::is(e, LEFT)) {
      if (e.type == buttons::PRESS) ui::pop();
      return;
    }
    if (!(buttons::is(e, OK) || buttons::is(e, RIGHT)) || e.type == buttons::REPEAT) return;
    Settings& s = app::settings;
    switch (lv.sel) {
      case S_WIFI: openWifiSetup(); return;
      case S_REFRESH: s.refreshIdx = (s.refreshIdx + 1) % opts::REFRESH_N; break;
      case S_BRIGHT:
        s.contrastIdx = (s.contrastIdx + 1) % opts::CONTRAST_N;
        gfx::setContrast(opts::CONTRAST[s.contrastIdx]);
        break;
      case S_SLEEP: s.sleepIdx = (s.sleepIdx + 1) % opts::SLEEP_N; break;
      case S_CLOCK: s.clockIdx = (s.clockIdx + 1) % opts::CLOCK_N; break;
      case S_TZ:
        openPicker(
            "Time zone", opts::TZ_N, s.tzIdx, [](int i, char* buf, size_t n) { opts::tzLabel(i, buf, n); },
            [](int i) {
              app::settings.tzIdx = i;
              app::saveSettings();
              net::applyTimezone();
            });
        return;
      case S_FORMAT: s.clock12h ^= 1; break;
      case S_ALERTS: openAlertSettings(); return;
      case S_PHONE: openNotifySettings(); return;
      case S_OTA: openOtaSettings(); return;
      case S_TX:
        s.txIdx = (s.txIdx + 1) % opts::TX_N;
        net::applyTxPower();
        break;
      case S_ABOUT: ui::push(&about); return;
      case S_RESET:
        openConfirm("Erase WiFi, servers and settings?", []() {
          gfx::busy("Resetting...");
          app::factoryReset();
        });
        return;
    }
    app::saveSettings();
  }

  void draw() override {
    gfx::header("Settings");
    lv.fix(N);
    for (int r = 0; r < gfx::ROWS; r++) {
      int k = lv.top + r;
      if (k >= N) break;
      int by = gfx::rowBaseline(r);
      gfx::row(r, k == lv.sel);
      u8g2.setFont(FONT_M);
      const Settings& s = app::settings;
      const char* label = "";
      char v[24] = "";
      switch (k) {
        case S_WIFI:
          label = "WiFi";
          strlcpy(v, app::hasWifi() ? app::wifiSsid() : "not set", sizeof(v));
          break;
        case S_REFRESH:
          label = "Refresh";
          snprintf(v, sizeof(v), "%us", opts::REFRESH_S[s.refreshIdx]);
          break;
        case S_BRIGHT: label = "Brightness"; strlcpy(v, opts::CONTRAST_LABEL[s.contrastIdx], sizeof(v)); break;
        case S_SLEEP: label = "Screen off"; strlcpy(v, opts::SLEEP_LABEL[s.sleepIdx], sizeof(v)); break;
        case S_CLOCK: label = "Clock after"; strlcpy(v, opts::CLOCK_LABEL[s.clockIdx], sizeof(v)); break;
        case S_TZ: label = "Time zone"; opts::tzLabel(s.tzIdx, v, sizeof(v)); break;
        case S_FORMAT: label = "Time format"; strlcpy(v, s.clock12h ? "12h" : "24h", sizeof(v)); break;
        case S_ALERTS: label = "Alerts"; strlcpy(v, s.alertsOn ? "On >" : "Off >", sizeof(v)); break;
        case S_PHONE: label = "Phone alerts"; strlcpy(v, s.notifyOn ? "On >" : "Off >", sizeof(v)); break;
        case S_OTA: label = "WiFi update"; strlcpy(v, s.otaOn ? "On >" : "Off >", sizeof(v)); break;
        case S_TX: label = "WiFi power"; strlcpy(v, opts::TX_LABEL[s.txIdx], sizeof(v)); break;
        case S_ABOUT: label = "About"; break;
        case S_RESET: label = "Factory reset"; break;
      }
      u8g2.drawStr(3, by, label);
      if (v[0]) {
        int lw = u8g2.getStrWidth(label) + 9;
        char fitted[24];
        gfx::fit(fitted, sizeof(fitted), v, 121 - lw);
        gfx::rightText(121, by, fitted);
      }
      gfx::rowEnd();
    }
    gfx::scrollbar(N, lv.top, gfx::ROWS);
  }

 private:
  enum {
    S_WIFI, S_REFRESH, S_BRIGHT, S_SLEEP, S_CLOCK, S_TZ, S_FORMAT,
    S_ALERTS, S_PHONE, S_OTA, S_TX, S_ABOUT, S_RESET, N
  };
  ListView lv;
  AboutScreen about;
};

static SettingsScreen settingsScreen;
static WifiScanScreen wifiScan;

void openSettings() { ui::push(&settingsScreen); }
void openWifiSetup() { ui::push(&wifiScan); }

}  // namespace screens
