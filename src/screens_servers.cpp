// Server list, per-server dashboard, container details and the server editor.
#include <Arduino.h>
#include <WiFi.h>
#include <math.h>
#include "alerts.h"
#include "app.h"
#include "net.h"
#include "screens.h"

namespace screens {
namespace {

using buttons::DOWN;
using buttons::LEFT;
using buttons::OK;
using buttons::RIGHT;
using buttons::UP;

int iconRowCy(int r) { return gfx::ROW_TOP + r * gfx::ROW_H + 5; }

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

void containerShortState(char* out, size_t n, const ContainerInfo& c) {
  switch (c.state) {
    case CS_RUNNING:
      if (c.health == CH_UNHEALTHY) snprintf(out, n, "unhlth");
      else if (c.cpu >= 0) snprintf(out, n, c.cpu < 100 ? "%.1f%%" : "%.0f%%", c.cpu);
      else snprintf(out, n, "up");
      break;
    case CS_RESTARTING: snprintf(out, n, "restart"); break;
    case CS_PAUSED: snprintf(out, n, "paused"); break;
    case CS_EXITED:
      if (c.exitCode != EXIT_NONE && c.exitCode != 0) snprintf(out, n, "exit %d", c.exitCode);
      else snprintf(out, n, "stopped");
      break;
    case CS_CREATED: snprintf(out, n, "created"); break;
    case CS_DEAD: snprintf(out, n, "dead"); break;
    case CS_REMOVING: snprintf(out, n, "removing"); break;
    default: snprintf(out, n, "?"); break;
  }
}

// Centered panel for "no data yet" / "offline".
void drawNoData(const ServerConfig& c, const ServerState* s) {
  char addr[72];
  app::formatAddress(c, addr, sizeof(addr));
  u8g2.setFont(FONT_M);
  bool waiting = !s || s->lastTryMs == 0 || (s->polling && !s->err[0]);
  if (!net::connected()) {
    gfx::centerText(28, "No WiFi");
  } else if (waiting) {
    static const char* const spin[4] = {"Connecting", "Connecting.", "Connecting..", "Connecting..."};
    gfx::centerText(28, spin[(millis() / 300) % 4]);
  } else {
    gfx::centerText(28, "OFFLINE");
  }
  u8g2.setFont(FONT_S);
  if (s && s->err[0] && net::connected()) gfx::centerText(40, s->err);
  char shown[26];
  gfx::fit(shown, sizeof(shown), addr, gfx::W);
  gfx::centerText(50, shown);
  gfx::centerText(61, "OK: retry  hold OK: edit");
}

}  // namespace

// ===========================================================================
class HomeScreen : public Screen {
 public:
  void enter() override { clearFocus(); }
  void resume() override { clearFocus(); }
  void selectServer(int i) { pending = 1 + i; }  // row is fixed up in draw (Overview may come and go)
  void selectSite(int i) { pending = 1000 + i; }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, count())) return;
    int idx;
    Kind k = kindAt(lv.sel, idx);
    if (buttons::is(e, OK) || buttons::is(e, RIGHT)) {
      if (e.type == buttons::REPEAT) return;
      switch (k) {
        case K_OVERVIEW: openOverview(); break;
        case K_SERVER: openDashboard(app::servers[idx].uid); break;
        case K_SITE: openSite(app::sites[idx].uid); break;
        case K_ADD: openAddMenu(); break;
        case K_GAMES: openGames(); break;
        case K_SETTINGS: openSettings(); break;
      }
    } else if (buttons::isLong(e, OK)) {
      if (k == K_SERVER) openServerMenu(idx);
      else if (k == K_SITE) openSiteMenu(idx);
    }
  }

  void draw() override {
    applyPending();
    int n = app::serverCount, ns = app::siteCount;
    lv.fix(count());
    alerts::Summary sm = alerts::summary();
    char right[12];
    snprintf(right, sizeof(right), "%d/%d up", sm.ok, sm.total);
    gfx::header("Servers", n + ns ? right : nullptr);

    for (int r = 0; r < gfx::ROWS; r++) {
      int i = lv.top + r;
      if (i >= count()) break;
      bool sel = i == lv.sel;
      int by = gfx::rowBaseline(r);
      int y = gfx::ROW_TOP + r * gfx::ROW_H;
      int idx;
      Kind k = kindAt(i, idx);
      gfx::row(r, sel);
      u8g2.setFont(FONT_M);
      switch (k) {
        case K_OVERVIEW: {
          // 2x2 grid icon
          u8g2.drawFrame(2, y + 2, 3, 3);
          u8g2.drawFrame(6, y + 2, 3, 3);
          u8g2.drawFrame(2, y + 6, 3, 3);
          u8g2.drawFrame(6, y + 6, 3, 3);
          u8g2.drawStr(12, by, "Overview");
          char info[20];
          if (sm.problems)
            snprintf(info, sizeof(info), "%d problem%s", sm.problems, sm.problems == 1 ? "" : "s");
          else if (sm.pending == sm.total)
            snprintf(info, sizeof(info), "...");
          else
            snprintf(info, sizeof(info), "all OK");
          u8g2.setFont(FONT_S);
          gfx::rightText(122, by, info);
          break;
        }
        case K_SERVER: {
          const ServerConfig& c = app::servers[idx];
          ServerState* s = app::stateFor(c.uid);
          gfx::icon(2, iconRowCy(r), serverIcon(s));
          char info[16];
          if (s && s->online && s->hasData) {
            if (s->data.dockerOk)
              snprintf(info, sizeof(info), "%.0f%% %u/%u", s->data.cpu, s->data.cRunning, s->data.cTotal);
            else
              snprintf(info, sizeof(info), "%.0f%%", s->data.cpu);
          } else if (s && s->lastTryMs && !s->online) {
            snprintf(info, sizeof(info), "offline");
          } else {
            snprintf(info, sizeof(info), "...");
          }
          char buf[16];
          nameRow(r, by, sel, app::displayName(c, buf, sizeof(buf)), info);
          break;
        }
        case K_SITE: {
          const SiteConfig& c = app::sites[idx];
          SiteState* s = app::siteStateFor(c.uid);
          gfx::icon(2, iconRowCy(r), siteIcon(s));
          char info[16];
          if (!s || !s->hasData)
            snprintf(info, sizeof(info), "...");
          else if (s->up)
            snprintf(info, sizeof(info), "%ums", s->ms);
          else
            snprintf(info, sizeof(info), "down");
          char buf[24];
          nameRow(r, by, sel, app::siteName(c, buf, sizeof(buf)), info);
          break;
        }
        case K_ADD:
          u8g2.drawStr(2, by, "+");
          u8g2.drawStr(12, by, "Add");
          u8g2.setFont(FONT_S);
          gfx::rightText(122, by, "server / website");
          break;
        case K_GAMES:  // little gamepad
          u8g2.drawRFrame(1, y + 2, 9, 6, 2);
          u8g2.drawPixel(3, y + 4);
          u8g2.drawPixel(7, y + 4);
          u8g2.drawStr(12, by, "Games");
          break;
        case K_SETTINGS:
          u8g2.drawHLine(2, y + 3, 6);
          u8g2.drawHLine(2, y + 5, 6);
          u8g2.drawHLine(2, y + 7, 6);
          u8g2.drawStr(12, by, "Settings");
          break;
      }
      gfx::rowEnd();
    }
    if (n + ns == 0) {
      u8g2.setFont(FONT_S);
      u8g2.drawStr(2, 50, "Run the agent on a server,");
      u8g2.drawStr(2, 59, "then add its IP or host.");
    }
    gfx::scrollbar(count(), lv.top, gfx::ROWS);
  }

 private:
  enum Kind { K_OVERVIEW, K_SERVER, K_SITE, K_ADD, K_GAMES, K_SETTINGS };

  static void clearFocus() {
    app::focusUid = 0;
    app::focusSiteUid = 0;
  }
  // Overview is only listed once there is something to watch.
  static bool hasOverview() { return app::serverCount + app::siteCount > 0; }
  static int count() { return (hasOverview() ? 1 : 0) + app::serverCount + app::siteCount + 3; }

  static Kind kindAt(int row, int& idx) {
    idx = 0;
    if (hasOverview()) {
      if (row == 0) return K_OVERVIEW;
      row--;
    }
    if (row < app::serverCount) {
      idx = row;
      return K_SERVER;
    }
    row -= app::serverCount;
    if (row < app::siteCount) {
      idx = row;
      return K_SITE;
    }
    row -= app::siteCount;
    return row == 0 ? K_ADD : row == 1 ? K_GAMES : K_SETTINGS;
  }

  void applyPending() {
    if (pending < 0) return;
    int off = hasOverview() ? 1 : 0;
    lv.sel = pending >= 1000 ? off + app::serverCount + (pending - 1000) : off + (pending - 1);
    pending = -1;
  }

  static void nameRow(int r, int by, bool sel, const char* name, const char* info) {
    u8g2.setFont(FONT_S);
    int iw = u8g2.getStrWidth(info);
    u8g2.drawStr(122 - iw, by, info);
    u8g2.setFont(FONT_M);
    int maxPx = 122 - iw - 4 - 12;
    if (sel)
      gfx::marquee(12, by, name, maxPx, gfx::ROW_TOP + r * gfx::ROW_H, gfx::ROW_H);
    else
      gfx::text(12, by, name, maxPx);
  }

  ListView lv;
  int pending = -1;
};

// ===========================================================================
class ServerMenuScreen : public Screen {
 public:
  void open(int index) {
    uid = app::servers[index].uid;
    lv = ListView();
    ui::push(this);
  }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, N)) return;
    if (buttons::is(e, LEFT)) return ui::pop();
    if (!buttons::is(e, OK) && !buttons::is(e, RIGHT)) return;
    int i = app::indexOf(uid);
    if (i < 0) return ui::pop();
    switch (lv.sel) {
      case 0:
        ui::pop();
        openDashboard(uid);
        break;
      case 1:
        ui::pop();
        openEditor(i);
        break;
      case 2:
      case 3: {
        int to = i + (lv.sel == 2 ? -1 : 1);
        if (to < 0 || to >= app::serverCount) {
          ui::toast(lv.sel == 2 ? "Already first" : "Already last");
          break;
        }
        app::moveServer(i, to - i);
        homeSelect(to);
        ui::pop();
        break;
      }
      case 4: {
        char q[48], buf[16];
        {
          app::Guard g;
          snprintf(q, sizeof(q), "Delete %s?", app::displayName(app::servers[i], buf, sizeof(buf)));
        }
        uint32_t target = uid;
        openConfirm(q, [target]() {
          app::removeServer(target);
          homeSelect(0);
          ui::pop();  // close this menu
          ui::toast("Server deleted");
        });
        break;
      }
    }
  }

  void draw() override {
    int i = app::indexOf(uid);
    char buf[16];
    gfx::header(i >= 0 ? app::displayName(app::servers[i], buf, sizeof(buf)) : "Server");
    static const char* const items[N] = {"Open", "Edit", "Move up", "Move down", "Delete"};
    u8g2.setFont(FONT_M);
    for (int r = 0; r < gfx::ROWS && lv.top + r < N; r++) {
      int k = lv.top + r;
      gfx::row(r, k == lv.sel);
      u8g2.drawStr(4, gfx::rowBaseline(r), items[k]);
      gfx::rowEnd();
    }
  }

 private:
  static const int N = 5;
  uint32_t uid = 0;
  ListView lv;
};

// ===========================================================================
// Start / stop / restart, sent to the agent (needs AGENT_ALLOW_CONTROL=1 there).
class ContainerActionScreen : public Screen {
 public:
  void open(uint32_t serverUid, const char* containerName, bool running) {
    uid = serverUid;
    strlcpy(name, containerName, sizeof(name));
    n = 0;
    if (running) {
      actions[n++] = A_RESTART;
      actions[n++] = A_STOP;
    } else {
      actions[n++] = A_START;
    }
    lv = ListView();
    ui::push(this);
  }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, n)) return;
    if (buttons::is(e, LEFT) && e.type == buttons::PRESS) return ui::pop();
    if (!(buttons::is(e, OK) || buttons::is(e, RIGHT)) || e.type != buttons::PRESS) return;
    int act = actions[lv.sel];
    char q[64];
    snprintf(q, sizeof(q), "%s %s?", LABEL[act], name);
    openConfirm(q, [this, act]() { run(act); });
  }

  void draw() override {
    gfx::header(name);
    for (int r = 0; r < n; r++) {
      gfx::row(r, r == lv.sel);
      u8g2.setFont(FONT_M);
      u8g2.drawStr(4, gfx::rowBaseline(r), LABEL[actions[r]]);
      gfx::rowEnd();
    }
    u8g2.setFont(FONT_S);
    u8g2.drawStr(2, 61, "Left: back");
  }

 private:
  enum { A_RESTART, A_STOP, A_START };
  static constexpr const char* LABEL[3] = {"Restart", "Stop", "Start"};
  static constexpr const char* VERB[3] = {"restart", "stop", "start"};

  void run(int act) {
    int i = app::indexOf(uid);
    if (i < 0) return ui::pop();
    ServerConfig cfg = app::servers[i];
    char busy[32];
    snprintf(busy, sizeof(busy), "%s...", act == A_RESTART ? "Restarting" : act == A_STOP ? "Stopping" : "Starting");
    gfx::busy(busy, name);
    char msg[64] = "";
    bool ok = net::containerAction(cfg, name, VERB[act], msg, sizeof(msg));
    app::requestRefresh(uid);
    ui::pop();  // back to the container
    if (ok)
      ui::toast(act == A_RESTART ? "Restarted" : act == A_STOP ? "Stopped" : "Started");
    else
      openMessage("Failed", msg);
  }

  uint32_t uid = 0;
  char name[28] = "";
  int actions[2];
  int n = 0;
  ListView lv;
};

constexpr const char* ContainerActionScreen::LABEL[3];
constexpr const char* ContainerActionScreen::VERB[3];
static ContainerActionScreen containerActions;

// ===========================================================================
class ContainerScreen : public Screen {
 public:
  void open(uint32_t serverUid, const char* containerName) {
    uid = serverUid;
    strlcpy(name, containerName, sizeof(name));
    ui::push(this);
  }

  void event(const buttons::Event& e) override {
    if (buttons::is(e, LEFT)) return ui::pop();
    if (buttons::is(e, OK)) {
      bool control = false, running = false, found = false;
      {
        app::Guard g;
        ServerState* s = app::stateFor(uid);
        int i = s && s->hasData ? find(s->data) : -1;
        if (i >= 0) {
          found = true;
          control = s->data.control;
          uint8_t st = s->data.containers[i].state;
          running = st == CS_RUNNING || st == CS_RESTARTING || st == CS_PAUSED;
        }
      }
      if (!found) return ui::pop();
      if (!control) return ui::toast("Control off on agent");
      containerActions.open(uid, name, running);
      return;
    }
    if (buttons::isLong(e, OK)) {
      app::requestRefresh(uid);
      ui::toast("Refreshing");
      return;
    }
    int dir = buttons::is(e, UP) ? -1 : buttons::is(e, DOWN) ? 1 : 0;
    if (!dir) return;
    app::Guard g;
    ServerState* s = app::stateFor(uid);
    if (!s || !s->hasData || !s->data.nContainers) return;
    int n = s->data.nContainers;
    int i = find(s->data);
    i = i < 0 ? 0 : (i + dir + n) % n;
    strlcpy(name, s->data.containers[i].name, sizeof(name));
  }

  void draw() override {
    ServerState* s = app::stateFor(uid);
    int i = s && s->hasData ? find(s->data) : -1;
    if (i < 0) {
      gfx::header(name);
      u8g2.setFont(FONT_M);
      gfx::centerText(36, "Container not found");
      return;
    }
    const ServerData& d = s->data;
    const ContainerInfo& c = d.containers[i];
    char pos[12];
    snprintf(pos, sizeof(pos), "%d/%d", i + 1, d.nContainers);
    gfx::header(c.name, pos);

    u8g2.setFont(FONT_S);
    char line[48];
    // 0: state
    gfx::icon(0, gfx::lineBaseline(0) - 3, gfx::containerIcon(c));
    stateText(line, sizeof(line), c);
    u8g2.drawStr(10, gfx::lineBaseline(0), line);
    // 1: Docker status text
    gfx::marquee(0, gfx::lineBaseline(1), c.status, gfx::W, gfx::LINE_TOP + gfx::LINE_H, gfx::LINE_H);
    // 2: usage
    if (c.state == CS_RUNNING && c.cpu >= 0) {
      char mem[12] = "-", lim[12] = "";
      if (c.memMB >= 0) snprintf(mem, sizeof(mem), c.memMB < 1000 ? "%.0fM" : "%.1fG", c.memMB < 1000 ? c.memMB : c.memMB / 1024);
      if (c.limMB > 0) snprintf(lim, sizeof(lim), c.limMB < 1000 ? "/%.0fM" : "/%.1fG", c.limMB < 1000 ? c.limMB : c.limMB / 1024);
      snprintf(line, sizeof(line), "CPU %.1f%%  Mem %s%s", c.cpu, mem, lim);
    } else {
      snprintf(line, sizeof(line), "CPU -  Mem -");
    }
    u8g2.drawStr(0, gfx::lineBaseline(2), line);
    // 3: image
    snprintf(line, sizeof(line), "Img %s", c.image);
    gfx::marquee(0, gfx::lineBaseline(3), line, gfx::W, gfx::LINE_TOP + 3 * gfx::LINE_H, gfx::LINE_H);
    // 4: compose project
    if (c.project[0]) {
      snprintf(line, sizeof(line), "Stack %s", c.project);
      gfx::text(0, gfx::lineBaseline(4), line, gfx::W);
    }
    // 5: attention / hint
    if (c.problem) {
      u8g2.drawBox(0, gfx::LINE_TOP + 5 * gfx::LINE_H, gfx::W, gfx::LINE_H);
      u8g2.setDrawColor(0);
      gfx::centerText(gfx::lineBaseline(5), "NEEDS ATTENTION");
      u8g2.setDrawColor(1);
    } else {
      gfx::rightText(gfx::W, gfx::lineBaseline(5), d.control ? "OK: actions  U/D: next" : "Up/Down: next");
    }
  }

 private:
  int find(const ServerData& d) const {
    for (int i = 0; i < d.nContainers; i++)
      if (!strcmp(d.containers[i].name, name)) return i;
    return -1;
  }

  static void stateText(char* out, size_t n, const ContainerInfo& c) {
    static const char* const names[] = {"Unknown", "Running", "Restarting", "Paused",
                                        "Exited", "Created", "Dead", "Removing"};
    const char* st = c.state < 8 ? names[c.state] : names[0];
    if (c.state == CS_EXITED && c.exitCode != EXIT_NONE)
      snprintf(out, n, "%s, code %d", st, c.exitCode);
    else if (c.health == CH_HEALTHY)
      snprintf(out, n, "%s, healthy", st);
    else if (c.health == CH_UNHEALTHY)
      snprintf(out, n, "%s, UNHEALTHY", st);
    else if (c.health == CH_STARTING)
      snprintf(out, n, "%s, starting", st);
    else
      snprintf(out, n, "%s", st);
  }

  uint32_t uid = 0;
  char name[28] = "";
};

static ContainerScreen containerScreen;

// ===========================================================================
// Pages: overview, history graphs, GPUs (only if the server has one), containers,
// system details. LEFT/RIGHT change page (LEFT on the first page goes back to the list).
class DashboardScreen : public Screen {
 public:
  void open(uint32_t serverUid) {
    uid = serverUid;
    page = 0;
    list = ListView();
    sysTop = gpuTop = 0;
    ui::push(this);
  }
  void enter() override { app::focusUid = uid; }
  void resume() override { app::focusUid = uid; }

  void event(const buttons::Event& e) override {
    if (buttons::is(e, LEFT)) {
      if (e.type == buttons::REPEAT) return;
      if (page == 0) return ui::pop();
      page--;
      if (page == P_GPU && !hasGpu()) page--;
      return;
    }
    if (buttons::is(e, RIGHT)) {
      if (page < PAGES - 1 && e.type == buttons::PRESS) {
        page++;
        if (page == P_GPU && !hasGpu()) page++;
      }
      return;
    }
    if (buttons::isLong(e, OK)) {
      if (page == 0) {
        int i = app::indexOf(uid);
        if (i >= 0) openEditor(i);
      } else {
        refresh();
      }
      return;
    }
    switch (page) {
      case 0:
        if (buttons::is(e, UP) || buttons::is(e, DOWN)) {
          if (e.type == buttons::REPEAT || app::serverCount < 2) return;
          int i = app::indexOf(uid);
          int n = app::serverCount;
          i = (i + (buttons::is(e, UP) ? n - 1 : 1)) % n;
          uid = app::servers[i].uid;
          app::focusUid = uid;
          list = ListView();
          sysTop = gpuTop = 0;
        } else if (buttons::is(e, OK)) {
          refresh();
        }
        break;
      case P_HISTORY:
        if (buttons::is(e, OK)) refresh();
        break;
      case P_GPU:
        if (buttons::is(e, UP) && gpuTop > 0) gpuTop--;
        else if (buttons::is(e, DOWN)) gpuTop++;  // clamped while drawing
        else if (buttons::is(e, OK)) refresh();
        break;
      case P_CONTAINERS: {
        int n = 0;
        char selected[28] = "";
        {
          app::Guard g;
          ServerState* s = app::stateFor(uid);
          if (s && s->hasData) {
            n = s->data.nContainers;
            if (list.sel < n) strlcpy(selected, s->data.containers[list.sel].name, sizeof(selected));
          }
        }
        if (list.nav(e, n)) return;
        if (buttons::is(e, OK) && selected[0]) containerScreen.open(uid, selected);
        break;
      }
      case P_SYSTEM:
        if (buttons::is(e, UP) && sysTop > 0) sysTop--;
        else if (buttons::is(e, DOWN)) sysTop++;  // clamped while drawing
        else if (buttons::is(e, OK)) refresh();
        break;
    }
  }

  void draw() override {
    int idx = app::indexOf(uid);
    if (idx < 0) {
      gfx::header("Server removed");
      return;
    }
    const ServerConfig& c = app::servers[idx];
    ServerState* s = app::stateFor(uid);
    char nameBuf[16];
    const char* name = app::displayName(c, nameBuf, sizeof(nameBuf));

    const char* right = nullptr;
    char rightBuf[16];
    if (s && s->hasData && !s->online) {
      right = "OFFLINE";
    } else if (page == P_CONTAINERS && s && s->hasData && s->data.dockerOk) {
      snprintf(rightBuf, sizeof(rightBuf), "%u/%u", s->data.cRunning, s->data.cTotal);
      right = rightBuf;
    }
    bool gpu = s && s->hasData && s->data.nGpus;
    if (page == P_GPU && !gpu) page = P_CONTAINERS;  // the GPU went away
    gfx::header(name, right, 15);
    u8g2.setDrawColor(0);
    gfx::dots(gfx::W - 13, 4, gpu ? PAGES : PAGES - 1, !gpu && page > P_GPU ? page - 1 : page);
    u8g2.setDrawColor(1);

    if (!s || !s->hasData) return drawNoData(c, s);
    switch (page) {
      case P_OVERVIEW: drawOverview(c, *s); break;
      case P_HISTORY: drawHistory(*s); break;
      case P_GPU: drawGpus(*s); break;
      case P_CONTAINERS: drawContainers(*s); break;
      case P_SYSTEM: drawSystem(c, *s); break;
    }
  }

 private:
  enum { P_OVERVIEW, P_HISTORY, P_GPU, P_CONTAINERS, P_SYSTEM, PAGES };

  bool hasGpu() {
    app::Guard g;
    ServerState* s = app::stateFor(uid);
    return s && s->hasData && s->data.nGpus;
  }

  void refresh() {
    app::requestRefresh(uid);
    ui::toast("Refreshing");
  }

  static void meter(int r, const char* label, float pct, const char* value) {
    int top = gfx::ROW_TOP + r * gfx::ROW_H;
    u8g2.setFont(FONT_S);
    u8g2.drawStr(0, top + 7, label);
    gfx::bar(17, top + 1, 56, 7, pct);
    gfx::rightText(gfx::W, top + 7, value);
  }

  void drawOverview(const ServerConfig& c, const ServerState& s) {
    const ServerData& d = s.data;
    char v[24];
    snprintf(v, sizeof(v), "%.0f%%", d.cpu);
    meter(0, "CPU", d.cpu, v);
    gfx::fmtPair(v, sizeof(v), d.memUsedMB, d.memTotalMB);
    meter(1, "RAM", d.memTotalMB ? 100.0f * d.memUsedMB / d.memTotalMB : 0, v);
    if (d.nDisks) {
      const DiskInfo& k = d.disks[0];
      gfx::fmtPair(v, sizeof(v), k.usedMB, k.totalMB);
      meter(2, "DSK", k.totalMB ? 100.0f * k.usedMB / k.totalMB : 0, v);
    }

    u8g2.setFont(FONT_S);
    int b3 = gfx::ROW_TOP + 3 * gfx::ROW_H + 7, b4 = gfx::ROW_TOP + 4 * gfx::ROW_H + 7;
    if (d.nGpus) {  // room for the GPU on the right: one load value, CPU temperature after it
      if (!isnan(d.temp))
        snprintf(v, sizeof(v), "Load %.2f %.0f\xb0" "C", d.load[0], d.temp);
      else
        snprintf(v, sizeof(v), "Load %.2f", d.load[0]);
      u8g2.drawStr(0, b3, v);
      float g = 0;
      for (int i = 0; i < d.nGpus; i++) g = max(g, d.gpus[i].util);
      snprintf(v, sizeof(v), "GPU %.0f%%", g);
      gfx::rightText(gfx::W, b3, v);
    } else {
      snprintf(v, sizeof(v), "Load %.2f %.2f", d.load[0], d.load[1]);
      u8g2.drawStr(0, b3, v);
      if (!isnan(d.temp)) {
        snprintf(v, sizeof(v), "%.0f\xb0" "C", d.temp);
        gfx::rightText(gfx::W, b3, v);
      }
    }

    char up[16];
    gfx::fmtDuration(up, sizeof(up), d.uptimeS);
    snprintf(v, sizeof(v), "Up %s", up);
    u8g2.drawStr(0, b4, v);
    if (d.dockerOk) {
      if (d.cProblems)
        snprintf(v, sizeof(v), "!%u  %u/%u run", d.cProblems, d.cRunning, d.cTotal);
      else
        snprintf(v, sizeof(v), "%u/%u run", d.cRunning, d.cTotal);
    } else {
      snprintf(v, sizeof(v), "no docker");
    }
    gfx::rightText(gfx::W, b4, v);
  }

  // CPU, RAM, network (and GPU) over the last ~30 minutes, newest on the right.
  void drawHistory(const ServerState& s) {
    const History& h = s.hist;
    const ServerData& d = s.data;
    bool gpu = d.nGpus > 0;
    // 3 graphs of 16-17 px, or 4 of 12 px when there is a GPU
    const int slots = gpu ? 4 : 3, slotH = gpu ? 13 : 17;
    auto slotTop = [&](int k) { return 12 + k * slotH; };
    auto label = [&](int k, const char* name, const char* now) {
      u8g2.drawStr(0, slotTop(k) + 6, name);
      u8g2.drawStr(0, slotTop(k) + (gpu ? 13 : 14), now);
    };
    auto pctGraph = [&](int k, const uint8_t* arr) {
      gfx::graph(27, slotTop(k), 100, slotH - 1, h.count, 100, [&h, arr](int i) {
        uint8_t v = arr[histIndex(h.head, h.count, i)];
        return v == HIST_GAP ? -1 : (int)v;
      });
    };
    char now[12];
    u8g2.setFont(FONT_S);
    snprintf(now, sizeof(now), "%.0f%%", d.cpu);
    label(0, "CPU", now);
    pctGraph(0, h.cpu);
    snprintf(now, sizeof(now), "%d%%", d.memTotalMB ? (int)(100ULL * d.memUsedMB / d.memTotalMB) : 0);
    label(1, "RAM", now);
    pctGraph(1, h.ram);
    if (gpu) {
      float g = 0;
      for (int i = 0; i < d.nGpus; i++) g = max(g, d.gpus[i].util);
      snprintf(now, sizeof(now), "%.0f%%", g);
      label(2, "GPU", now);
      pctGraph(2, h.gpu);
    }
    // Network (scaled to the busiest sample)
    int maxKb = 1;
    for (int i = 0; i < h.count; i++) {
      uint16_t v = h.net[histIndex(h.head, h.count, i)];
      if (v != HIST_GAP16 && v > maxKb) maxKb = v;
    }
    gfx::fmtRate(now, sizeof(now), maxKb * 1024UL);
    int k = slots - 1;
    label(k, "NET", now);
    gfx::graph(27, slotTop(k), 100, gfx::H - slotTop(k) - 1, h.count, maxKb, [&h](int i) {
      uint16_t v = h.net[histIndex(h.head, h.count, i)];
      return v == HIST_GAP16 ? -1 : (int)v;
    });
    if (h.count < 2) {
      const char* msg = "Collecting...";  // the first samples arrive within a minute
      int w = u8g2.getStrWidth(msg) + 10, x = (gfx::W - w) / 2;
      u8g2.setDrawColor(0);
      u8g2.drawBox(x, 30, w, 11);
      u8g2.setDrawColor(1);
      u8g2.drawFrame(x, 30, w, 11);
      gfx::centerText(38, msg);
    }
  }

  // Two GPUs per screen: name, temperature/power, usage bar and memory bar.
  void drawGpus(const ServerState& s) {
    const ServerData& d = s.data;
    int n = d.nGpus;
    int maxTop = n > 2 ? n - 2 : 0;
    if (gpuTop > maxTop) gpuTop = maxTop;
    u8g2.setFont(FONT_S);
    char v[24], t[20];
    for (int r = 0; r < 2 && gpuTop + r < n; r++) {
      const GpuInfo& g = d.gpus[gpuTop + r];
      int top = 12 + r * 26;
      if (r) u8g2.drawHLine(0, top - 2, gfx::W - 3);
      // line 1: name ... 71C 312W
      t[0] = 0;
      if (!isnan(g.temp)) snprintf(t, sizeof(t), "%.0f\xb0" "C", g.temp);
      if (!isnan(g.powerW)) snprintf(t + strlen(t), sizeof(t) - strlen(t), "%s%.0fW", t[0] ? " " : "", g.powerW);
      int tw = u8g2.getStrWidth(t);
      if (n > 1) snprintf(v, sizeof(v), "%d %s", gpuTop + r, g.name);
      else strlcpy(v, g.name, sizeof(v));
      gfx::text(0, top + 6, v, gfx::W - 4 - tw - 4);
      gfx::rightText(gfx::W - 3, top + 6, t);
      // line 2: usage
      u8g2.drawStr(0, top + 15, "Use");
      gfx::bar(17, top + 9, 56, 7, g.util < 0 ? 0 : g.util);
      if (g.util < 0) strlcpy(v, "n/a", sizeof(v));
      else snprintf(v, sizeof(v), "%.0f%%", g.util);
      gfx::rightText(gfx::W - 3, top + 15, v);
      // line 3: memory
      u8g2.drawStr(0, top + 23, "Mem");
      gfx::bar(17, top + 17, 56, 7, g.memTotalMB ? 100.0f * g.memUsedMB / g.memTotalMB : 0);
      gfx::fmtPair(v, sizeof(v), g.memUsedMB, g.memTotalMB);
      gfx::rightText(gfx::W - 3, top + 23, v);
    }
    if (n > 2) {  // scroll position
      int trackTop = 12, trackH = gfx::H - trackTop;
      int thumbH = trackH * 2 / n;
      int thumbY = trackTop + (trackH - thumbH) * gpuTop / maxTop;
      u8g2.drawVLine(gfx::W - 1, thumbY, thumbH);
    }
  }

  void drawContainers(const ServerState& s) {
    const ServerData& d = s.data;
    if (!d.dockerOk) {
      u8g2.setFont(FONT_M);
      gfx::centerText(32, "Docker unavailable");
      u8g2.setFont(FONT_S);
      gfx::centerText(46, d.dockerErr[0] ? d.dockerErr : "-");
      return;
    }
    int n = d.nContainers;
    if (!n) {
      u8g2.setFont(FONT_M);
      gfx::centerText(36, "No containers");
      return;
    }
    list.fix(n);
    for (int r = 0; r < gfx::ROWS; r++) {
      int i = list.top + r;
      if (i >= n) break;
      const ContainerInfo& c = d.containers[i];
      bool sel = i == list.sel;
      int by = gfx::rowBaseline(r);
      gfx::row(r, sel);
      gfx::icon(2, iconRowCy(r), gfx::containerIcon(c));
      char st[12];
      containerShortState(st, sizeof(st), c);
      u8g2.setFont(FONT_S);
      int sw = u8g2.getStrWidth(st);
      u8g2.drawStr(122 - sw, by, st);
      u8g2.setFont(FONT_M);
      int maxPx = 122 - sw - 4 - 12;
      if (sel)
        gfx::marquee(12, by, c.name, maxPx, gfx::ROW_TOP + r * gfx::ROW_H, gfx::ROW_H);
      else
        gfx::text(12, by, c.name, maxPx);
      gfx::rowEnd();
    }
    gfx::scrollbar(n, list.top, gfx::ROWS);
    // More containers on the server than the device keeps: say so on the last row.
    if (d.cTotal > n && list.top + gfx::ROWS >= n && n < gfx::ROWS) {
      char more[24];
      snprintf(more, sizeof(more), "+%u more on server", d.cTotal - n);
      u8g2.setFont(FONT_S);
      u8g2.drawStr(12, gfx::rowBaseline(n), more);
    }
  }

  void drawSystem(const ServerConfig& c, const ServerState& s) {
    const ServerData& d = s.data;
    char lines[20 + 2 * MAX_GPUS][26];
    int n = 0;
    char a[16], b[16];
    gfx::fmtRate(a, sizeof(a), d.rxBps);
    gfx::fmtRate(b, sizeof(b), d.txBps);
    snprintf(lines[n++], 26, "Net rx %s/s tx %s/s", a, b);
    snprintf(lines[n++], 26, "CPU %.1f%% of %u cores", d.cpu, d.cores);
    snprintf(lines[n++], 26, "Load %.2f %.2f %.2f", d.load[0], d.load[1], d.load[2]);
    gfx::fmtPair(a, sizeof(a), d.memUsedMB, d.memTotalMB);
    snprintf(lines[n++], 26, "Mem  %s", a);
    if (d.swapTotalMB) {
      gfx::fmtPair(a, sizeof(a), d.swapUsedMB, d.swapTotalMB);
      snprintf(lines[n++], 26, "Swap %s", a);
    }
    for (int i = 0; i < d.nDisks; i++) {
      const DiskInfo& k = d.disks[i];
      gfx::fmtPair(a, sizeof(a), k.usedMB, k.totalMB);
      unsigned pct = k.totalMB ? (unsigned)(100ULL * k.usedMB / k.totalMB) : 0;
      if (!strcmp(k.mount, "/"))
        snprintf(lines[n++], 26, "Disk / %s %u%%", a, pct);
      else
        snprintf(lines[n++], 26, "%.10s %s %u%%", k.mount, a, pct);
    }
    if (!isnan(d.temp)) snprintf(lines[n++], 26, "Temp %.1f\xb0" "C", d.temp);
    for (int i = 0; i < d.nGpus; i++) {
      const GpuInfo& g = d.gpus[i];
      snprintf(lines[n++], 26, "GPU%d %.20s", i, g.name);
      gfx::fmtPair(a, sizeof(a), g.memUsedMB, g.memTotalMB);
      int len = snprintf(lines[n], 26, " %.0f%% %s", g.util < 0 ? 0 : g.util, a);
      if (!isnan(g.temp) && len < 25) len += snprintf(lines[n] + len, 26 - len, " %.0fC", g.temp);
      if (!isnan(g.powerW) && len < 25) snprintf(lines[n] + len, 26 - len, " %.0fW", g.powerW);
      n++;
    }
    gfx::fmtDuration(a, sizeof(a), d.uptimeS);
    snprintf(lines[n++], 26, "Uptime %s", a);
    snprintf(lines[n++], 26, "%.25s", d.os[0] ? d.os : "OS unknown");
    snprintf(lines[n++], 26, "Kernel %.18s", d.kernel);
    snprintf(lines[n++], 26, "Docker %.18s", d.dockerOk ? d.dockerVer : "unavailable");
    char addr[72];
    app::formatAddress(c, addr, sizeof(addr));
    snprintf(lines[n++], 26, "%.25s", addr);
    snprintf(lines[n++], 26, "Agent %.18s", d.agentVer);
    gfx::fmtDuration(a, sizeof(a), (millis() - s.lastOkMs) / 1000);
    snprintf(lines[n++], 26, "Updated %s ago", a);
    if (!s.online && s.err[0]) snprintf(lines[n++], 26, "Err %.21s", s.err);

    int maxTop = n > gfx::LINES ? n - gfx::LINES : 0;
    if (sysTop > maxTop) sysTop = maxTop;
    u8g2.setFont(FONT_S);
    for (int r = 0; r < gfx::LINES && sysTop + r < n; r++) u8g2.drawStr(0, gfx::lineBaseline(r), lines[sysTop + r]);
    if (n > gfx::LINES) {
      int trackTop = gfx::LINE_TOP, trackH = gfx::H - trackTop;
      int thumbH = max(4, trackH * gfx::LINES / n);
      int thumbY = trackTop + (trackH - thumbH) * sysTop / maxTop;
      u8g2.drawVLine(gfx::W - 1, thumbY, thumbH);
    }
  }

  uint32_t uid = 0;
  int page = 0;
  ListView list;
  int sysTop = 0;
  int gpuTop = 0;
};

// ===========================================================================
// Digit editor for the IP address (4 octets) or the port.
class NumberEditorScreen : public Screen {
 public:
  void openIp(uint8_t* ip, std::function<void()> cb) {
    ipTarget = ip;
    portTarget = nullptr;
    changed = cb;
    count = 12;
    for (int o = 0; o < 4; o++) {
      digits[o * 3] = ip[o] / 100;
      digits[o * 3 + 1] = ip[o] / 10 % 10;
      digits[o * 3 + 2] = ip[o] % 10;
    }
    cur = (ip[0] || ip[1] || ip[2]) ? 9 : 0;  // network part prefilled: start at the host part
    ui::push(this);
  }

  void openPort(uint16_t* port, std::function<void()> cb) {
    ipTarget = nullptr;
    portTarget = port;
    changed = cb;
    count = 5;
    uint32_t p = *port;
    for (int i = 4; i >= 0; i--) {
      digits[i] = p % 10;
      p /= 10;
    }
    cur = 0;
    ui::push(this);
  }

  void event(const buttons::Event& e) override {
    int top = maxDigit(cur) + 1;  // first digit of an octet is 0-2, of a port 0-6
    if (buttons::is(e, UP)) digits[cur] = (digits[cur] + 1) % top;
    else if (buttons::is(e, DOWN)) digits[cur] = (digits[cur] + top - 1) % top;
    else if (buttons::is(e, RIGHT)) cur = min(cur + 1, count - 1);
    else if (buttons::is(e, LEFT)) {
      if (cur > 0) cur--;
      else if (e.type == buttons::PRESS) ui::pop();  // cancel
    } else if (e.id == OK) {
      apply();
    }
  }

  void draw() override {
    gfx::header(ipTarget ? "Server IP address" : "Agent port");
    u8g2.setFont(FONT_L);
    char textBuf[16];
    int chars = 0, curChar = 0;
    for (int i = 0; i < count; i++) {
      if (ipTarget && i && i % 3 == 0) textBuf[chars++] = '.';
      if (i == cur) curChar = chars;
      textBuf[chars++] = '0' + digits[i];
    }
    textBuf[chars] = '\0';
    const int cw = 7;
    int x0 = (gfx::W - chars * cw) / 2;
    int base = 36;
    u8g2.drawStr(x0, base, textBuf);
    // Highlight the digit being edited, with arrows above and below.
    int cx = x0 + curChar * cw;
    u8g2.setDrawColor(2);
    u8g2.drawBox(cx - 1, base - 12, cw + 1, 15);
    u8g2.setDrawColor(1);
    u8g2.drawTriangle(cx + 3, base - 17, cx, base - 14, cx + 6, base - 14);
    u8g2.drawTriangle(cx + 3, base + 7, cx, base + 4, cx + 6, base + 4);

    u8g2.setFont(FONT_S);
    u8g2.drawStr(0, 54, "Up/Down digit  L/R move");
    u8g2.drawStr(0, 63, "OK save  Left at 1st: back");
  }

 private:
  int maxDigit(int i) const {
    if (ipTarget) return i % 3 == 0 ? 2 : 9;
    return i == 0 ? 6 : 9;
  }

  void apply() {
    if (ipTarget) {
      uint8_t ip[4];
      for (int o = 0; o < 4; o++) {
        int v = digits[o * 3] * 100 + digits[o * 3 + 1] * 10 + digits[o * 3 + 2];
        if (v > 255) {
          cur = o * 3;
          ui::toast("Each part is 0-255");
          return;
        }
        ip[o] = v;
      }
      memcpy(ipTarget, ip, 4);
    } else {
      uint32_t v = 0;
      for (int i = 0; i < 5; i++) v = v * 10 + digits[i];
      if (v < 1 || v > 65535) {
        ui::toast("Port is 1-65535");
        return;
      }
      *portTarget = v;
    }
    auto cb = changed;
    ui::pop();
    if (cb) cb();
  }

  uint8_t digits[12] = {};
  int count = 12;
  int cur = 0;
  uint8_t* ipTarget = nullptr;
  uint16_t* portTarget = nullptr;
  std::function<void()> changed;
};

static NumberEditorScreen numberEditor;

// ===========================================================================
class EditorScreen : public Screen {
 public:
  void open(int index) {
    if (index >= 0) {
      cfg = app::servers[index];
      isNew = false;
    } else {
      memset(&cfg, 0, sizeof(cfg));
      cfg.port = DEFAULT_AGENT_PORT;
      if (WiFi.isConnected()) {  // same subnet as the tracker: only the last part to enter
        IPAddress me = WiFi.localIP();
        cfg.ip[0] = me[0];
        cfg.ip[1] = me[1];
        cfg.ip[2] = me[2];
      }
      isNew = true;
    }
    changed = false;
    lv = ListView();
    ui::push(this);
  }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, count())) return;
    if (buttons::is(e, LEFT)) {
      if (e.type == buttons::REPEAT) return;
      if (changed || isNew)
        openConfirm(isNew ? "Discard this server?" : "Discard changes?", []() { ui::pop(); });
      else
        ui::pop();
      return;
    }
    if (!(buttons::is(e, OK) || buttons::is(e, RIGHT)) || e.type == buttons::REPEAT) return;
    switch (lv.sel) {
      case FIELD_IP:
        numberEditor.openIp(cfg.ip, [this]() {
          changed = true;
          if (cfg.host[0]) {
            cfg.host[0] = '\0';  // an IP was entered: use it instead of the host name
            ui::toast("Using the IP address");
          }
        });
        break;
      case FIELD_HOST:
        openKeyboard("Host (empty = use IP)", cfg.host, sizeof(cfg.host) - 1, [this](const char* t) {
          char clean[64];
          if (!cleanHost(t, clean, sizeof(clean))) {
            ui::toast("Use a-z 0-9 . - only");
            return;
          }
          strlcpy(cfg.host, clean, sizeof(cfg.host));
          changed = true;
        });
        break;
      case FIELD_PORT: numberEditor.openPort(&cfg.port, [this]() { changed = true; }); break;
      case FIELD_NAME:
        openKeyboard("Name (empty = auto)", cfg.name, sizeof(cfg.name) - 1, [this](const char* t) {
          strlcpy(cfg.name, t, sizeof(cfg.name));
          changed = true;
        });
        break;
      case FIELD_TOKEN:
        openKeyboard("Token (empty = none)", cfg.token, sizeof(cfg.token) - 1, [this](const char* t) {
          strlcpy(cfg.token, t, sizeof(cfg.token));
          changed = true;
        });
        break;
      case FIELD_TEST: test(); break;
      case FIELD_SAVE: save(); break;
      case FIELD_DELETE: remove(); break;
    }
  }

  void draw() override {
    gfx::header(isNew ? "Add server" : "Edit server");
    lv.fix(count());
    for (int r = 0; r < gfx::ROWS; r++) {
      int k = lv.top + r;
      if (k >= count()) break;
      int by = gfx::rowBaseline(r);
      gfx::row(r, k == lv.sel);
      u8g2.setFont(FONT_M);
      char v[24] = "";
      const char* label = "";
      switch (k) {
        case FIELD_IP:
          label = "IP";
          if (cfg.host[0])
            strlcpy(v, "(using host)", sizeof(v));
          else
            gfx::fmtIp(v, sizeof(v), cfg.ip);
          break;
        case FIELD_HOST: label = "Host"; strlcpy(v, cfg.host[0] ? cfg.host : "(none)", sizeof(v)); break;
        case FIELD_PORT: label = "Port"; snprintf(v, sizeof(v), "%u", cfg.port); break;
        case FIELD_NAME: label = "Name"; strlcpy(v, cfg.name[0] ? cfg.name : "(auto)", sizeof(v)); break;
        case FIELD_TOKEN: label = "Token"; strlcpy(v, cfg.token[0] ? "(set)" : "(none)", sizeof(v)); break;
        case FIELD_TEST: label = "Test connection"; break;
        case FIELD_SAVE: label = "Save"; break;
        case FIELD_DELETE: label = "Delete server"; break;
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
    gfx::scrollbar(count(), lv.top, gfx::ROWS);
  }

 private:
  enum { FIELD_IP, FIELD_HOST, FIELD_PORT, FIELD_NAME, FIELD_TOKEN, FIELD_TEST, FIELD_SAVE, FIELD_DELETE, FIELD_COUNT };

  int count() const { return isNew ? FIELD_DELETE : FIELD_COUNT; }  // nothing to delete yet when adding

  void remove() {
    char q[48], buf[16];
    {
      app::Guard g;
      snprintf(q, sizeof(q), "Delete %s?", app::displayName(cfg, buf, sizeof(buf)));
    }
    uint32_t target = cfg.uid;
    openConfirm(q, [target]() {
      app::removeServer(target);
      homeSelect(0);
      ui::popToRoot();  // the editor and the server's dashboard are gone
      ui::toast("Server deleted");
    });
  }

  // Host names: letters, digits, '.' and '-' (lower-cased). Empty is allowed (= use the IP).
  static bool cleanHost(const char* in, char* out, size_t n) {
    size_t j = 0;
    for (size_t i = 0; in[i] && j < n - 1; i++) {
      char ch = in[i];
      if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
      if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-')) return false;
      out[j++] = ch;
    }
    out[j] = '\0';
    return true;
  }

  bool validate() {
    if (!cfg.host[0] && (!cfg.ip[0] || cfg.ip[3] == 0 || cfg.ip[3] == 255)) {
      lv.sel = FIELD_IP;
      ui::toast("Enter an IP or host");
      return false;
    }
    if (!cfg.port) {
      lv.sel = FIELD_PORT;
      ui::toast("Enter the port");
      return false;
    }
    return true;
  }

  void test() {
    if (!validate()) return;
    char addr[72], shown[26];
    app::formatAddress(cfg, addr, sizeof(addr));
    gfx::fit(shown, sizeof(shown), addr, gfx::W - 10);
    gfx::busy("Testing...", shown);
    char msg[80];
    bool ok = net::testServer(cfg, msg, sizeof(msg));
    openMessage(ok ? "Connected" : "Failed", msg);
  }

  void save() {
    if (!validate()) return;
    if (app::isDuplicate(cfg)) {
      ui::toast("Already in the list");
      return;
    }
    if (isNew) {
      if (!app::addServer(cfg)) {
        ui::toast("Max 8 servers");
        return;
      }
      homeSelect(app::serverCount - 1);
    } else {
      app::updateServer(cfg);
    }
    ui::pop();
    ui::toast("Saved");
  }

  ServerConfig cfg;
  bool isNew = true;
  bool changed = false;
  ListView lv;
};

// ===========================================================================
static HomeScreen homeScreen;
static ServerMenuScreen serverMenu;
static DashboardScreen dashboard;
static EditorScreen editor;

Screen* home() { return &homeScreen; }
void homeSelect(int index) { homeScreen.selectServer(index); }
void homeSelectSite(int index) { homeScreen.selectSite(index); }
void openDashboard(uint32_t uid) { dashboard.open(uid); }
void openServerMenu(int index) { serverMenu.open(index); }
void openEditor(int index) { editor.open(index); }

}  // namespace screens
