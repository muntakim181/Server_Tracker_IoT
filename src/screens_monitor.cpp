// Overview, alert pop-up and history, website checks, the clock screensaver,
// and the Alerts / Phone alerts / Wireless update settings.
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include "alerts.h"
#include "app.h"
#include "net.h"
#include "notify.h"
#include "ota.h"
#include "screens.h"

namespace screens {
namespace {

using buttons::DOWN;
using buttons::LEFT;
using buttons::OK;
using buttons::RIGHT;
using buttons::UP;

const int LIST_W = 124;

// Selectable FONT_S line (6 per screen).
void lineRow(int r, bool sel) {
  u8g2.setDrawColor(1);
  if (sel) {
    u8g2.drawBox(0, gfx::LINE_TOP + r * gfx::LINE_H, LIST_W, gfx::LINE_H);
    u8g2.setDrawColor(0);
  }
}
int lineCy(int r) { return gfx::LINE_TOP + r * gfx::LINE_H + 4; }

void lineScroll(int count, int top) {
  if (count <= gfx::LINES) return;
  int trackH = gfx::H - gfx::LINE_TOP;
  int thumbH = max(4, trackH * gfx::LINES / count);
  int thumbY = gfx::LINE_TOP + (trackH - thumbH) * top / (count - gfx::LINES);
  u8g2.drawVLine(gfx::W - 1, thumbY, thumbH);
}

bool isOk(const buttons::Event& e) { return (buttons::is(e, OK) || buttons::is(e, RIGHT)) && e.type == buttons::PRESS; }
bool isBack(const buttons::Event& e) { return buttons::is(e, LEFT) && e.type == buttons::PRESS; }

uint8_t serverIcon(const ServerState* s) {
  if (!s || (!s->hasData && s->lastTryMs == 0)) return gfx::IC_PENDING;
  if (!s->online) return gfx::IC_ERROR;
  if (s->data.cProblems || s->alerts) return gfx::IC_WARN;
  return gfx::IC_OK;
}

uint8_t siteIcon(const SiteState* s) {
  if (!s || !s->hasData) return gfx::IC_PENDING;
  return s->up ? gfx::IC_OK : gfx::IC_ERROR;
}

void siteStatus(char* out, size_t n, const SiteState* s) {
  if (!s || !s->hasData)
    snprintf(out, n, "...");
  else if (s->up)
    snprintf(out, n, "%ums", s->ms);
  else if (s->code > 0)
    snprintf(out, n, "HTTP %d", s->code);
  else
    snprintf(out, n, "down");
}

const char* onOff(uint8_t v) { return v ? "On" : "Off"; }

// Menu row: label on the left, value on the right (FONT_M).
void settingRow(int r, bool sel, const char* label, const char* value) {
  gfx::row(r, sel);
  u8g2.setFont(FONT_M);
  int by = gfx::rowBaseline(r);
  u8g2.drawStr(3, by, label);
  if (value && value[0]) {
    int lw = u8g2.getStrWidth(label) + 9;
    char fitted[24];
    gfx::fit(fitted, sizeof(fitted), value, 121 - lw);
    gfx::rightText(121, by, fitted);
  }
  gfx::rowEnd();
}

void openTarget(bool isSite, uint32_t uid) {
  if (!uid) return;
  if (isSite) {
    if (app::siteIndexOf(uid) >= 0) openSite(uid);
  } else if (app::indexOf(uid) >= 0) {
    openDashboard(uid);
  }
}

}  // namespace

// ===========================================================================
class PickerScreen : public Screen {
 public:
  void open(const char* t, int n, int cur, std::function<void(int, char*, size_t)> lab, std::function<void(int)> cb) {
    strlcpy(title, t, sizeof(title));
    count = n;
    label = lab;
    chosen = cb;
    lv = ListView();
    lv.sel = cur;
    lv.fix(n);
    ui::push(this);
  }
  void event(const buttons::Event& e) override {
    if (lv.nav(e, count)) return;
    if (isBack(e)) return ui::pop();
    if (isOk(e)) {
      auto cb = chosen;
      int v = lv.sel;
      ui::pop();
      if (cb) cb(v);
    }
  }
  void draw() override {
    gfx::header(title);
    lv.fix(count);
    for (int r = 0; r < gfx::ROWS && lv.top + r < count; r++) {
      int k = lv.top + r;
      char buf[24];
      label(k, buf, sizeof(buf));
      gfx::row(r, k == lv.sel);
      u8g2.setFont(FONT_M);
      u8g2.drawStr(3, gfx::rowBaseline(r), buf);
      gfx::rowEnd();
    }
    gfx::scrollbar(count, lv.top, gfx::ROWS);
  }

 private:
  char title[24];
  int count = 0;
  ListView lv;
  std::function<void(int, char*, size_t)> label;
  std::function<void(int)> chosen;
};

// ===========================================================================
// Every server and website on one screen.
class OverviewScreen : public Screen {
 public:
  void enter() override {
    lv = ListView();
    lv.visible = gfx::LINES;
  }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, count())) return;
    if (isBack(e)) return ui::pop();
    if (!isOk(e)) return;
    int i = lv.sel, n = app::serverCount;
    if (i < n)
      openDashboard(app::servers[i].uid);
    else if (i < n + app::siteCount)
      openSite(app::sites[i - n].uid);
    else
      openAlertLog();
  }

  void draw() override {
    alerts::Summary sm = alerts::summary();
    char right[16];
    snprintf(right, sizeof(right), "%d/%d OK", sm.ok, sm.total);
    gfx::header("Overview", sm.total ? right : nullptr);
    lv.fix(count());
    int n = app::serverCount, ns = app::siteCount;
    u8g2.setFont(FONT_S);
    for (int r = 0; r < gfx::LINES; r++) {
      int i = lv.top + r;
      if (i >= count()) break;
      int by = gfx::lineBaseline(r);
      lineRow(r, i == lv.sel);
      char nameBuf[24], info[20];
      const char* name;
      int ic = -1;
      if (i < n) {
        const ServerConfig& c = app::servers[i];
        ServerState* s = app::stateFor(c.uid);
        name = app::displayName(c, nameBuf, sizeof(nameBuf));
        ic = serverIcon(s);
        if (s && s->online && s->hasData) {
          const ServerData& d = s->data;
          int ram = d.memTotalMB ? (int)(100ULL * d.memUsedMB / d.memTotalMB) : 0;
          if (d.cProblems)
            snprintf(info, sizeof(info), "!%u C%.0f R%d", d.cProblems, d.cpu, ram);
          else
            snprintf(info, sizeof(info), "C%.0f R%d", d.cpu, ram);
        } else if (s && s->lastTryMs && !s->online) {
          snprintf(info, sizeof(info), "offline");
        } else {
          snprintf(info, sizeof(info), "...");
        }
      } else if (i < n + ns) {
        const SiteConfig& c = app::sites[i - n];
        SiteState* s = app::siteStateFor(c.uid);
        name = app::siteName(c, nameBuf, sizeof(nameBuf));
        ic = siteIcon(s);
        siteStatus(info, sizeof(info), s);
      } else {
        name = "Recent alerts";
        snprintf(info, sizeof(info), "%d", alerts::logCount());
      }
      int x = 1;
      if (ic >= 0) {
        gfx::icon(1, lineCy(r), ic);
        x = 10;
      }
      int iw = u8g2.getStrWidth(info);
      u8g2.drawStr(121 - iw, by, info);
      gfx::text(x, by, name, 121 - iw - 3 - x);
      u8g2.setDrawColor(1);
    }
    lineScroll(count(), lv.top);
  }

 private:
  int count() const { return app::serverCount + app::siteCount + 1; }
  ListView lv;
};

// ===========================================================================
class AlertLogScreen : public Screen {
 public:
  void enter() override {
    lv = ListView();
    lv.visible = gfx::LINES;
  }

  void event(const buttons::Event& e) override {
    int n;
    {
      app::Guard g;
      n = alerts::logCount();
    }
    if (lv.nav(e, n)) return;
    if (isBack(e)) return ui::pop();
    if (isOk(e)) {
      alerts::Event ev;
      bool got;
      {
        app::Guard g;
        got = alerts::logAt(lv.sel, ev);
      }
      if (got) openTarget(ev.isSite, ev.uid);
    }
  }

  void draw() override {
    int n = alerts::logCount();
    gfx::header("Recent alerts");
    if (!n) {
      u8g2.setFont(FONT_M);
      gfx::centerText(34, "No alerts yet");
      u8g2.setFont(FONT_S);
      gfx::centerText(48, "Problems show up here");
      return;
    }
    lv.fix(n);
    u8g2.setFont(FONT_S);
    for (int r = 0; r < gfx::LINES && lv.top + r < n; r++) {
      int i = lv.top + r;
      alerts::Event e;
      if (!alerts::logAt(i, e)) break;
      bool sel = i == lv.sel;
      int by = gfx::lineBaseline(r);
      lineRow(r, sel);
      gfx::icon(1, lineCy(r), e.recovered ? gfx::IC_OK : gfx::IC_WARN);
      char age[12], text[64];
      gfx::fmtDuration(age, sizeof(age), (millis() - e.ms) / 1000);
      snprintf(text, sizeof(text), "%s: %s", e.who, e.what);
      int aw = u8g2.getStrWidth(age);
      u8g2.drawStr(121 - aw, by, age);
      int maxPx = 121 - aw - 3 - 10;
      if (sel)
        gfx::marquee(10, by, text, maxPx, gfx::LINE_TOP + r * gfx::LINE_H, gfx::LINE_H);
      else
        gfx::text(10, by, text, maxPx);
      u8g2.setDrawColor(1);
    }
    lineScroll(n, lv.top);
  }

 private:
  ListView lv;
};

// ===========================================================================
// Pops up over anything (also games, which pause) when a problem starts.
class AlertScreen : public Screen {
 public:
  void add(const alerts::Event& e) {
    if (n == MAXQ) {
      memmove(q, q + 1, sizeof(q[0]) * (MAXQ - 1));
      n--;
    }
    q[n++] = e;
    flashUntil = millis() + 4000;
    lastBeepMs = millis();
    reminders = 0;
  }

  void leave() override { n = 0; }
  bool keepAwake() const override { return true; }

  void tick() override {
    // Not acknowledged: beep again every minute, three times at most.
    if (n && reminders < 3 && millis() - lastBeepMs > 60000) {
      reminders++;
      lastBeepMs = millis();
      buzzer::alert();
    }
  }

  void event(const buttons::Event& e) override {
    if (e.type == buttons::REPEAT || !n) return;
    if (e.id == RIGHT) {  // open the server / website
      alerts::Event ev = q[0];
      n = 0;
      ui::pop();
      openTarget(ev.isSite, ev.uid);
    } else if (e.id == OK || e.id == LEFT) {
      memmove(q, q + 1, sizeof(q[0]) * (n - 1));
      n--;
      if (!n) ui::pop();
      flashUntil = 0;
    }
  }

  void draw() override {
    if (!n) {
      gfx::header("Alert");
      return;
    }
    const alerts::Event& e = q[0];
    char pos[8];
    snprintf(pos, sizeof(pos), "1/%d", n);
    gfx::header("! ALERT", n > 1 ? pos : nullptr);
    u8g2.setFont(FONT_M);
    gfx::marquee(2, 24, e.who, 124, 14, 12);
    u8g2.setFont(FONT_S);
    char lines[2][26];
    int k = wrap(e.what, 25, lines, 2);
    for (int i = 0; i < k; i++) u8g2.drawStr(2, 35 + i * 9, lines[i]);
    uint32_t age = (millis() - e.ms) / 1000;
    char line[32];
    if (age < 5) {
      snprintf(line, sizeof(line), "just now");
    } else {
      char a[12];
      gfx::fmtDuration(a, sizeof(a), age);
      snprintf(line, sizeof(line), "%s ago", a);
    }
    u8g2.drawStr(2, 53, line);
    u8g2.drawHLine(0, 55, gfx::W);
    gfx::centerText(63, e.uid ? (n > 1 ? "OK: next   RIGHT: open" : "OK: close  RIGHT: open")
                              : (n > 1 ? "OK: next" : "OK: close"));
    if ((int32_t)(flashUntil - millis()) > 0 && (millis() / 250) % 2) {  // flash to catch the eye
      u8g2.setDrawColor(2);
      u8g2.drawBox(0, 0, gfx::W, gfx::H);
      u8g2.setDrawColor(1);
    }
  }

 private:
  static const int MAXQ = 6;
  alerts::Event q[MAXQ];
  int n = 0;
  uint32_t flashUntil = 0, lastBeepMs = 0;
  int reminders = 0;
};

// ===========================================================================
class SiteScreen : public Screen {
 public:
  void open(uint32_t u) {
    uid = u;
    ui::push(this);
  }
  void enter() override { app::focusSiteUid = uid; }
  void resume() override { app::focusSiteUid = uid; }
  void leave() override { app::focusSiteUid = 0; }

  void event(const buttons::Event& e) override {
    if (isBack(e)) return ui::pop();
    if (buttons::isLong(e, OK)) {
      int i = app::siteIndexOf(uid);
      if (i >= 0) openSiteEditor(i);
      return;
    }
    if (buttons::is(e, OK) && e.type == buttons::PRESS) {
      app::requestSiteRefresh(uid);
      ui::toast("Checking");
      return;
    }
    if ((buttons::is(e, UP) || buttons::is(e, DOWN)) && e.type == buttons::PRESS && app::siteCount > 1) {
      int n = app::siteCount;
      int i = app::siteIndexOf(uid);
      i = (i + (buttons::is(e, UP) ? n - 1 : 1)) % n;
      uid = app::sites[i].uid;
      app::focusSiteUid = uid;
    }
  }

  void draw() override {
    int i = app::siteIndexOf(uid);
    if (i < 0) {
      gfx::header("Website removed");
      return;
    }
    const SiteConfig& c = app::sites[i];
    SiteState* s = app::siteStateFor(uid);
    char nb[24];
    const char* right = !s || !s->hasData ? nullptr : s->up ? "UP" : "DOWN";
    gfx::header(app::siteName(c, nb, sizeof(nb)), right);
    u8g2.setFont(FONT_S);
    gfx::marquee(0, gfx::lineBaseline(0), c.url, gfx::W, gfx::LINE_TOP, gfx::LINE_H);
    if (!s || !s->hasData) {
      u8g2.setFont(FONT_M);
      gfx::centerText(38, !net::connected() ? "No WiFi" : "Checking...");
      u8g2.setFont(FONT_S);
      gfx::centerText(61, "hold OK: edit");
      return;
    }
    char line[40];
    u8g2.setFont(FONT_M);
    if (s->up)
      snprintf(line, sizeof(line), "UP %u ms", s->ms);
    else
      snprintf(line, sizeof(line), "DOWN");
    u8g2.drawStr(0, 31, line);
    u8g2.setFont(FONT_S);
    if (s->code > 0)
      snprintf(line, sizeof(line), "HTTP %d", s->code);
    else
      snprintf(line, sizeof(line), "%.14s", s->err);
    gfx::rightText(gfx::W, 31, line);

    char a[12], b[12];
    gfx::fmtDuration(a, sizeof(a), (millis() - s->changedMs) / 1000);
    gfx::fmtDuration(b, sizeof(b), (millis() - s->lastTryMs) / 1000);
    snprintf(line, sizeof(line), "%s %s  (checked %s)", s->up ? "Up" : "Down", a, b);
    gfx::text(0, 41, line, gfx::W);

    // Response time, last ~30 minutes
    int maxMs = 1;
    for (int k = 0; k < s->count; k++) {
      uint16_t v = s->hist[histIndex(s->head, s->count, k)];
      if (v != HIST_GAP16 && v > maxMs) maxMs = v;
    }
    char m[8];
    if (maxMs >= 1000)
      snprintf(m, sizeof(m), "%.1fs", maxMs / 1000.0f);
    else
      snprintf(m, sizeof(m), "%dms", maxMs);
    u8g2.drawStr(0, 51, m);
    u8g2.drawStr(0, 61, "30m");
    const SiteState* st = s;
    gfx::graph(27, 45, 100, 18, st->count, maxMs, [st](int k) {
      uint16_t v = st->hist[histIndex(st->head, st->count, k)];
      return v == HIST_GAP16 ? -1 : (int)v;
    });
  }

 private:
  uint32_t uid = 0;
};

// ===========================================================================
class SiteEditorScreen : public Screen {
 public:
  void open(int index) {
    if (index >= 0) {
      cfg = app::sites[index];
      isNew = false;
    } else {
      memset(&cfg, 0, sizeof(cfg));
      isNew = true;
    }
    changed = false;
    lv = ListView();
    ui::push(this);
  }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, count())) return;
    if (isBack(e)) {
      if (changed || isNew)
        openConfirm(isNew ? "Discard this website?" : "Discard changes?", []() { ui::pop(); });
      else
        ui::pop();
      return;
    }
    if (!isOk(e)) return;
    switch (lv.sel) {
      case SF_URL:
        openKeyboard("Website URL", cfg.url[0] ? cfg.url : "https://", sizeof(cfg.url) - 1, [this](const char* t) {
          char clean[sizeof(cfg.url)];
          if (!normalize(t, clean, sizeof(clean))) {
            ui::toast("Use http(s)://host/...");
            return;
          }
          strlcpy(cfg.url, clean, sizeof(cfg.url));
          changed = true;
        });
        break;
      case SF_NAME:
        openKeyboard("Name (empty = auto)", cfg.name, sizeof(cfg.name) - 1, [this](const char* t) {
          strlcpy(cfg.name, t, sizeof(cfg.name));
          changed = true;
        });
        break;
      case SF_TEST: {
        if (!validate()) return;
        char shown[26];
        u8g2.setFont(FONT_S);
        gfx::fit(shown, sizeof(shown), cfg.url, gfx::W - 10);
        gfx::busy("Checking...", shown);
        char msg[64];
        bool ok = net::testSite(cfg, msg, sizeof(msg));
        openMessage(ok ? "Website is up" : "Failed", msg);
        break;
      }
      case SF_SAVE: save(); break;
      case SF_DELETE: {
        char q[48], nb[24];
        snprintf(q, sizeof(q), "Delete %s?", app::siteName(cfg, nb, sizeof(nb)));
        uint32_t target = cfg.uid;
        openConfirm(q, [target]() {
          app::removeSite(target);
          homeSelect(0);
          ui::popToRoot();
          ui::toast("Website deleted");
        });
        break;
      }
    }
  }

  void draw() override {
    gfx::header(isNew ? "Add website" : "Edit website");
    lv.fix(count());
    for (int r = 0; r < gfx::ROWS && lv.top + r < count(); r++) {
      int k = lv.top + r;
      char v[40] = "";
      const char* label = "";
      switch (k) {
        case SF_URL: {
          label = "URL";
          const char* u = strstr(cfg.url, "://");
          strlcpy(v, cfg.url[0] ? (u ? u + 3 : cfg.url) : "(none)", sizeof(v));
          break;
        }
        case SF_NAME: label = "Name"; strlcpy(v, cfg.name[0] ? cfg.name : "(auto)", sizeof(v)); break;
        case SF_TEST: label = "Test"; break;
        case SF_SAVE: label = "Save"; break;
        case SF_DELETE: label = "Delete website"; break;
      }
      settingRow(r, k == lv.sel, label, v);
    }
    if (count() <= 4) {  // room left under the rows
      u8g2.setFont(FONT_S);
      u8g2.drawStr(2, 61, "Up = any answer below 400");
    }
  }

 private:
  enum { SF_URL, SF_NAME, SF_TEST, SF_SAVE, SF_DELETE, SF_COUNT };

  int count() const { return isNew ? SF_DELETE : SF_COUNT; }

  // Trims spaces, adds https:// when there's no scheme, checks the rest.
  static bool normalize(const char* in, char* out, size_t n) {
    while (*in == ' ') in++;
    char tmp[128];
    strlcpy(tmp, in, sizeof(tmp));
    size_t len = strlen(tmp);
    while (len && tmp[len - 1] == ' ') tmp[--len] = '\0';
    if (!len) return false;
    if (strstr(tmp, "://"))
      strlcpy(out, tmp, n);
    else
      snprintf(out, n, "https://%s", tmp);
    const char* host;
    if (!strncmp(out, "https://", 8))
      host = out + 8;
    else if (!strncmp(out, "http://", 7))
      host = out + 7;
    else
      return false;
    if (!*host || *host == '/' || *host == ':') return false;
    for (const char* p = out; *p; p++)
      if (*p == ' ') return false;
    return true;
  }

  bool validate() {
    if (!cfg.url[0]) {
      lv.sel = SF_URL;
      ui::toast("Enter the URL");
      return false;
    }
    return true;
  }

  void save() {
    if (!validate()) return;
    for (int i = 0; i < app::siteCount; i++) {
      if (app::sites[i].uid != cfg.uid && !strcmp(app::sites[i].url, cfg.url)) {
        ui::toast("Already in the list");
        return;
      }
    }
    if (isNew) {
      if (!app::addSite(cfg)) {
        ui::toast("Max 6 websites");
        return;
      }
      homeSelectSite(app::siteCount - 1);
    } else {
      app::updateSite(cfg);
    }
    ui::pop();
    ui::toast("Saved");
  }

  SiteConfig cfg;
  bool isNew = true, changed = false;
  ListView lv;
};

// ===========================================================================
class SiteMenuScreen : public Screen {
 public:
  void open(int index) {
    uid = app::sites[index].uid;
    lv = ListView();
    ui::push(this);
  }
  void event(const buttons::Event& e) override {
    if (lv.nav(e, N)) return;
    if (isBack(e)) return ui::pop();
    if (!isOk(e)) return;
    int i = app::siteIndexOf(uid);
    if (i < 0) return ui::pop();
    switch (lv.sel) {
      case 0:
        ui::pop();
        openSite(uid);
        break;
      case 1:
        ui::pop();
        openSiteEditor(i);
        break;
      case 2: {
        char q[48], nb[24];
        snprintf(q, sizeof(q), "Delete %s?", app::siteName(app::sites[i], nb, sizeof(nb)));
        uint32_t target = uid;
        openConfirm(q, [target]() {
          app::removeSite(target);
          homeSelect(0);
          ui::pop();
          ui::toast("Website deleted");
        });
        break;
      }
    }
  }
  void draw() override {
    int i = app::siteIndexOf(uid);
    char nb[24];
    gfx::header(i >= 0 ? app::siteName(app::sites[i], nb, sizeof(nb)) : "Website");
    static const char* const items[N] = {"Open", "Edit", "Delete"};
    for (int r = 0; r < N; r++) settingRow(r, r == lv.sel, items[r], nullptr);
  }

 private:
  static const int N = 3;
  uint32_t uid = 0;
  ListView lv;
};

// ===========================================================================
class AddMenuScreen : public Screen {
 public:
  void enter() override { lv = ListView(); }
  void event(const buttons::Event& e) override {
    if (lv.nav(e, 2)) return;
    if (isBack(e)) return ui::pop();
    if (!isOk(e)) return;
    if (lv.sel == 0) {
      if (app::serverCount >= MAX_SERVERS) return ui::toast("Max 8 servers");
      ui::pop();
      openEditor(-1);
    } else {
      if (app::siteCount >= MAX_SITES) return ui::toast("Max 6 websites");
      ui::pop();
      openSiteEditor(-1);
    }
  }
  void draw() override {
    gfx::header("Add");
    char a[16], b[16];
    snprintf(a, sizeof(a), "%u/%u", app::serverCount, MAX_SERVERS);
    snprintf(b, sizeof(b), "%u/%u", app::siteCount, MAX_SITES);
    settingRow(0, lv.sel == 0, "Server (agent)", a);
    settingRow(1, lv.sel == 1, "Website check", b);
    u8g2.setFont(FONT_S);
    u8g2.drawStr(2, 45, "Server: CPU, RAM, Docker...");
    u8g2.drawStr(2, 54, "  needs the agent running");
    u8g2.drawStr(2, 63, "Website: is a URL up?");
  }

 private:
  ListView lv;
};

// ===========================================================================
// Big clock after a while without key presses. Any key goes back.
class ClockScreen : public Screen {
 public:
  uint16_t frameMs() const override { return 500; }
  void event(const buttons::Event&) override { ui::pop(); }

  void draw() override {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    // Move a little every minute so the same pixels aren't lit all day.
    int ox = (t.tm_min % 3 - 1) * 5, oy = ((t.tm_min / 3) % 3 - 1) * 2;
    int cx = 64 + ox, base = 36 + oy;

    int h = t.tm_hour;
    bool pm = h >= 12;
    if (app::settings.clock12h) {
      h %= 12;
      if (!h) h = 12;
    }
    char hs[4], ms[4];
    snprintf(hs, sizeof(hs), app::settings.clock12h ? "%d" : "%02d", h);
    snprintf(ms, sizeof(ms), "%02d", t.tm_min);
    u8g2.setFont(u8g2_font_logisoso28_tn);
    int hw = u8g2.getStrWidth(hs), mw = u8g2.getStrWidth(ms);
    u8g2.drawStr(cx - 4 - hw, base, hs);
    u8g2.drawStr(cx + 5, base, ms);
    if (t.tm_sec % 2 == 0) {  // blinking colon
      u8g2.drawBox(cx - 1, base - 21, 3, 3);
      u8g2.drawBox(cx - 1, base - 9, 3, 3);
    }
    u8g2.setFont(FONT_S);
    if (app::settings.clock12h) u8g2.drawStr(cx + 7 + mw, base - 21, pm ? "PM" : "AM");

    char date[24];
    strftime(date, sizeof(date), "%a %d %b %Y", &t);
    int dw = u8g2.getStrWidth(date);
    u8g2.drawStr(cx - dw / 2, base + 11, date);

    alerts::Summary sm = alerts::summary();
    if (!sm.total) return;
    char line[28];
    uint8_t ic;
    if (sm.problems) {
      snprintf(line, sizeof(line), "%d need%s attention", sm.problems, sm.problems == 1 ? "s" : "");
      ic = gfx::IC_WARN;
    } else if (sm.pending == sm.total) {
      snprintf(line, sizeof(line), "Checking...");
      ic = gfx::IC_PENDING;
    } else {
      snprintf(line, sizeof(line), "All %d OK", sm.ok);
      ic = gfx::IC_OK;
    }
    int lw = u8g2.getStrWidth(line) + 10;
    int x = cx - lw / 2;
    gfx::icon(x, base + 20, ic);
    u8g2.drawStr(x + 10, base + 23, line);
  }
};

// ===========================================================================
class AlertSettingsScreen : public Screen {
 public:
  void enter() override { lv = ListView(); }
  void event(const buttons::Event& e) override {
    if (lv.nav(e, N)) return;
    if (isBack(e)) return ui::pop();
    if (!isOk(e)) return;
    Settings& s = app::settings;
    switch (lv.sel) {
      case 0: s.alertsOn ^= 1; break;
      case 1: s.alertOffline ^= 1; break;
      case 2: s.cpuIdx = (s.cpuIdx + 1) % opts::LIMIT_N; break;
      case 3: s.ramIdx = (s.ramIdx + 1) % opts::LIMIT_N; break;
      case 4: s.diskIdx = (s.diskIdx + 1) % opts::LIMIT_N; break;
      case 5: s.gpuTempIdx = (s.gpuTempIdx + 1) % opts::GPU_TEMP_N; break;
      case 6: s.alertDocker ^= 1; break;
      case 7: s.alertSites ^= 1; break;
      case 8:
        s.beepOn ^= 1;
        if (s.beepOn) buzzer::alert();
        break;
      case 9: alerts::raiseTest(); return;
      case 10: openAlertLog(); return;
    }
    app::saveSettings();
  }
  void draw() override {
    gfx::header("Alerts");
    lv.fix(N);
    const Settings& s = app::settings;
    for (int r = 0; r < gfx::ROWS && lv.top + r < N; r++) {
      int k = lv.top + r;
      const char* label = "";
      const char* v = "";
      switch (k) {
        case 0: label = "Alerts"; v = onOff(s.alertsOn); break;
        case 1: label = "Server down"; v = onOff(s.alertOffline); break;
        case 2: label = "CPU above"; v = opts::LIMIT_LABEL[s.cpuIdx]; break;
        case 3: label = "RAM above"; v = opts::LIMIT_LABEL[s.ramIdx]; break;
        case 4: label = "Disk above"; v = opts::LIMIT_LABEL[s.diskIdx]; break;
        case 5: label = "GPU above"; v = opts::GPU_TEMP_LABEL[s.gpuTempIdx]; break;
        case 6: label = "Containers"; v = onOff(s.alertDocker); break;
        case 7: label = "Website down"; v = onOff(s.alertSites); break;
        case 8: label = "Beep"; v = PIN_BUZZER >= 0 ? onOff(s.beepOn) : "no pin"; break;
        case 9: label = "Test alert"; break;
        case 10: label = "Recent alerts"; break;
      }
      // Everything below the master switch is greyed out (shown in brackets) while alerts are off.
      char shown[12];
      if (!s.alertsOn && k >= 1 && k <= 8 && v[0]) {
        snprintf(shown, sizeof(shown), "(%s)", v);
        v = shown;
      }
      settingRow(r, k == lv.sel, label, v);
    }
    gfx::scrollbar(N, lv.top, gfx::ROWS);
  }

 private:
  static const int N = 11;
  ListView lv;
};

// ===========================================================================
class NotifySettingsScreen : public Screen {
 public:
  void enter() override { lv = ListView(); }
  void event(const buttons::Event& e) override {
    if (lv.nav(e, N)) return;
    if (isBack(e)) return ui::pop();
    if (!isOk(e)) return;
    Settings& s = app::settings;
    switch (lv.sel) {
      case 0:
        if (!s.notifyOn && !app::notifyTopic()[0]) {  // need a topic first
          editTopic(true);
          return;
        }
        s.notifyOn ^= 1;
        break;
      case 1:
        openKeyboard("ntfy server", app::notifyServer(), 63, [](const char* t) {
          if (!t[0] || strchr(t, ' ')) return ui::toast("No spaces");
          app::saveNotify(t, app::notifyTopic());
        });
        return;
      case 2: editTopic(false); return;
      case 3: s.notifyRecovered ^= 1; break;
      case 4: {
        if (!app::notifyTopic()[0]) return ui::toast("Set a topic first");
        gfx::busy("Sending test...");
        char err[32];
        bool ok = notify::send("Server Tracker", "Test message: phone alerts work", false, err, sizeof(err));
        openMessage(ok ? "Sent" : "Failed", ok ? "Check the ntfy app on your phone." : err);
        return;
      }
    }
    app::saveSettings();
  }

  void draw() override {
    gfx::header("Phone alerts");
    lv.fix(N);
    const Settings& s = app::settings;
    for (int r = 0; r < gfx::ROWS && lv.top + r < N; r++) {
      int k = lv.top + r;
      const char* label = "";
      const char* v = "";
      switch (k) {
        case 0: label = "Phone alerts"; v = onOff(s.notifyOn); break;
        case 1: label = "Server"; v = app::notifyServer(); break;
        case 2: label = "Topic"; v = app::notifyTopic()[0] ? app::notifyTopic() : "(not set)"; break;
        case 3: label = "When fixed"; v = onOff(s.notifyRecovered); break;
        case 4: label = "Send test"; break;
      }
      settingRow(r, k == lv.sel, label, v);
    }
  }

 private:
  static const int N = 5;

  static void editTopic(bool thenEnable) {
    openKeyboard("ntfy topic (a-z 0-9 _-)", app::notifyTopic(), 63, [thenEnable](const char* t) {
      for (const char* p = t; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
          return ui::toast("Use a-z 0-9 _ - only");
      }
      app::saveNotify(app::notifyServer(), t);
      if (thenEnable && t[0]) {
        app::settings.notifyOn = 1;
        app::saveSettings();
      }
    });
  }

  ListView lv;
};

// ===========================================================================
class OtaSettingsScreen : public Screen {
 public:
  void enter() override { lv = ListView(); }
  void event(const buttons::Event& e) override {
    if (lv.nav(e, N)) return;
    if (isBack(e)) return ui::pop();
    if (!isOk(e)) return;
    Settings& s = app::settings;
    if (lv.sel == 0) {
      if (!s.otaOn && strlen(app::otaPassword()) < 8) return editPassword(true);
      s.otaOn ^= 1;
      app::saveSettings();
    } else {
      editPassword(false);
    }
  }

  void draw() override {
    gfx::header("Wireless update");
    const Settings& s = app::settings;
    settingRow(0, lv.sel == 0, "Wireless update", onOff(s.otaOn));
    settingRow(1, lv.sel == 1, "Password", strlen(app::otaPassword()) >= 8 ? "(set)" : "(not set)");
    u8g2.setFont(FONT_S);
    char line[32];
    snprintf(line, sizeof(line), "Name %s.local", DEVICE_HOSTNAME);
    u8g2.drawStr(2, 43, line);
    if (net::connected())
      snprintf(line, sizeof(line), "IP %s :3232", WiFi.localIP().toString().c_str());
    else
      snprintf(line, sizeof(line), "IP -  (no WiFi)");
    u8g2.drawStr(2, 52, line);
    const char* st = !s.otaOn ? "Off: USB only" : ota::running() ? "Ready for an update" : "Waiting for WiFi";
    u8g2.drawStr(2, 61, st);
  }

 private:
  static const int N = 2;

  static void editPassword(bool thenEnable) {
    openKeyboard("Update password (8+)", "", 32, [thenEnable](const char* t) {
      if (strlen(t) < 8) return ui::toast("At least 8 characters");
      app::saveOtaPassword(t);
      if (thenEnable) {
        app::settings.otaOn = 1;
        app::saveSettings();
      }
      ui::toast("Password saved");
    });
  }

  ListView lv;
};

// ===========================================================================
static PickerScreen picker;
static OverviewScreen overview;
static AlertLogScreen alertLog;
static AlertScreen alertScreen;
static SiteScreen siteScreen;
static SiteEditorScreen siteEditor;
static SiteMenuScreen siteMenu;
static AddMenuScreen addMenu;
static ClockScreen clockScreen;
static AlertSettingsScreen alertSettings;
static NotifySettingsScreen notifySettings;
static OtaSettingsScreen otaSettings;

void openPicker(const char* title, int count, int current, std::function<void(int, char*, size_t)> label,
                std::function<void(int)> chosen) {
  picker.open(title, count, current, label, chosen);
}
void openOverview() { ui::push(&overview); }
void openAlertLog() { ui::push(&alertLog); }
void openAddMenu() { ui::push(&addMenu); }
void openSite(uint32_t uid) { siteScreen.open(uid); }
void openSiteEditor(int index) { siteEditor.open(index); }
void openSiteMenu(int index) { siteMenu.open(index); }
void openAlertSettings() { ui::push(&alertSettings); }
void openNotifySettings() { ui::push(&notifySettings); }
void openOtaSettings() { ui::push(&otaSettings); }

void checkAlerts() {
  alerts::Event e;
  bool any = false;
  while (alerts::takeNew(e)) {
    alertScreen.add(e);
    any = true;
  }
  if (!any) return;
  ui::wake();
  buzzer::alert();
  if (!ui::contains(&alertScreen)) ui::push(&alertScreen);
}

void setupScreensaver() {
  ui::setScreensaver(&clockScreen, []() { return net::timeValid(); });
}

}  // namespace screens
