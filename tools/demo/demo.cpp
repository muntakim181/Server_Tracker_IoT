// Scripted demo for the README GIF. Runs the real firmware screens (src/) on a PC
// with fake servers, presses buttons on a timeline, and records every frame the
// firmware sends to the display, with its timestamp. Build + run: tools/demo/build.sh
#include <Arduino.h>
#include <cmath>
#include <vector>
#include "alerts.h"
#include "app.h"
#include "gfx.h"
#include "parse.h"
#include "screens.h"
#include "ui.h"
namespace buttons { void inject(uint8_t id, uint8_t type); extern uint32_t g_lastAct; }
using namespace buttons;

// ---- recording -------------------------------------------------------------
static bool recording = true;
static uint32_t pausedAt = 0, pausedTotal = 0;  // skipped time is cut out of the timeline
static FILE* framesOut;
static FILE* captionsOut;
void onSendBuffer(u8g2_t* u) {
  if (!recording) return;
  uint32_t ms = g_millis - pausedTotal;
  fwrite(&ms, 4, 1, framesOut);
  fwrite(u8g2_GetBufferPtr(u), 1, 1024, framesOut);  // SH1106 page layout, 128 x 8 pages
}
static void caption(const char* text) { fprintf(captionsOut, "%u\t%s\n", g_millis - pausedTotal, text); }
static void pause() {
  recording = false;
  pausedAt = g_millis;
}
static void resume() {
  pausedTotal += g_millis - pausedAt;
  recording = true;
}

// ---- fake servers ------------------------------------------------------------
static const char* GPU_BOX = R"JSON({"v":1,"agent":"1.2.0","name":"gpu-box","os":"Ubuntu 24.04.1 LTS","kernel":"6.8.0-49","up":1987654,
  "cpu":41.0,"cores":32,"load":[9.84,9.10,8.42],"mem":[71200,128000],"swap":[0,8191],
  "disks":[{"m":"/","u":612000,"t":1863000},{"m":"/data","u":5210000,"t":7450000}],"net":[52428800,3145728],"temp":58.0,"ctl":true,
  "gpus":[{"n":"RTX 4090","u":96,"mu":21650,"mt":24564,"t":71,"p":402.5},
          {"n":"RTX 3090","u":58,"mu":11020,"mt":24576,"t":64,"p":245.1}],
  "docker":{"ok":true,"err":"","ver":"27.3.1","run":5,"total":5,"bad":0,"c":[
   {"n":"vllm-server","i":"vllm/vllm-openai:v0.6","s":"running","st":"Up 3 days","h":"","x":null,"p":"llm","cpu":310.2,"mem":18200,"lim":0,"b":false},
   {"n":"jupyter","i":"jupyter/pytorch:latest","s":"running","st":"Up 3 days","h":"","x":null,"p":"lab","cpu":4.1,"mem":2900,"lim":0,"b":false},
   {"n":"comfyui","i":"comfyui:cu124","s":"running","st":"Up 20 hours","h":"","x":null,"p":"art","cpu":22.0,"mem":6100,"lim":0,"b":false},
   {"n":"grafana","i":"grafana/grafana:11","s":"running","st":"Up 3 days (healthy)","h":"healthy","x":null,"p":"mon","cpu":0.4,"mem":95,"lim":0,"b":false},
   {"n":"prometheus","i":"prom/prometheus","s":"running","st":"Up 3 days","h":"","x":null,"p":"mon","cpu":1.2,"mem":410,"lim":0,"b":false}]}})JSON";
static const char* NAS = R"JSON({"v":1,"agent":"1.2.0","name":"nas-01","os":"Debian 12","kernel":"6.1.0","up":3456789,
  "cpu":18.4,"cores":4,"load":[0.91,0.80,0.75],"mem":[5950,16010],"swap":[120,4095],
  "disks":[{"m":"/","u":40100,"t":117000},{"m":"/tank","u":9100000,"t":15600000}],"net":[1310720,245760],"temp":44.5,"ctl":true,"gpus":[],
  "docker":{"ok":true,"err":"","ver":"27.3.1","run":4,"total":4,"bad":0,"c":[
   {"n":"nextcloud","i":"nextcloud:29","s":"running","st":"Up 6 days","h":"","x":null,"p":"cloud","cpu":3.5,"mem":310,"lim":0,"b":false},
   {"n":"jellyfin","i":"jellyfin/jellyfin:10.10","s":"running","st":"Up 6 days (healthy)","h":"healthy","x":null,"p":"media","cpu":12.5,"mem":845,"lim":0,"b":false},
   {"n":"immich","i":"immich-server:v1.120","s":"running","st":"Up 6 days","h":"","x":null,"p":"photos","cpu":2.1,"mem":610,"lim":0,"b":false},
   {"n":"postgres","i":"postgres:16-alpine","s":"running","st":"Up 6 days","h":"","x":null,"p":"photos","cpu":0.8,"mem":120,"lim":0,"b":false}]}})JSON";
static const char* WEB = R"JSON({"v":1,"agent":"1.2.0","name":"web-prod","os":"Debian 12","kernel":"6.1.0","up":864000,
  "cpu":23.0,"cores":4,"load":[0.5,0.4,0.3],"mem":[2100,8000],"swap":[0,0],
  "disks":[{"m":"/","u":30000,"t":80000}],"net":[204800,102400],"temp":null,"gpus":[],
  "docker":{"ok":true,"err":"","ver":"27.3.1","run":3,"total":3,"bad":0,"c":[]}})JSON";

static ServerConfig srv[3];
static SiteConfig site[2];

static void load(ServerState* s, const char* json) {
  JsonDocument doc;
  deserializeJson(doc, json);
  char err[32];
  if (!parseSummary(doc.as<JsonVariantConst>(), s->data, err, sizeof err)) printf("parse failed: %s\n", err);
  s->hasData = s->online = true;
  s->lastOkMs = s->lastTryMs = g_millis;
}

static int clampPct(double v) { return v < 0 ? 0 : v > 100 ? 100 : (int)v; }

// One history sample per server, with values that wander like real load.
static void pushSample(ServerState* s, int phase, int t) {
  History& h = s->hist;
  ServerData& d = s->data;
  d.cpu = clampPct(d.cores > 16 ? 45 + 25 * sin((t + phase) / 7.0) + (rand() % 9) : 15 + 10 * sin((t + phase) / 5.0) + (rand() % 6));
  h.cpu[h.head] = (uint8_t)d.cpu;
  h.ram[h.head] = d.memTotalMB ? (uint8_t)(100ULL * d.memUsedMB / d.memTotalMB) : 0;
  h.net[h.head] = (uint16_t)(d.cores > 16 ? 9000 + 7000 * sin((t + phase) / 4.0) : 600 + 400 * sin(t / 3.0));
  float g = -1;
  for (int i = 0; i < d.nGpus; i++) {
    d.gpus[i].util = clampPct((i ? 50 : 88) + (i ? 25 : 10) * sin((t + 3 * i) / 6.0) + rand() % 6);
    g = max(g, d.gpus[i].util);
  }
  h.gpu[h.head] = g < 0 ? HIST_GAP : (uint8_t)g;
  h.head = (h.head + 1) % HISTORY_LEN;
  if (h.count < HISTORY_LEN) h.count++;
}

static int tick = 0;
static uint32_t nextTick = 0;
static void liveUpdate() {  // "poll" every 1.5 s so the numbers and graphs move
  if (g_millis < nextTick) return;
  nextTick = g_millis + 1500;
  app::Guard g;
  tick++;
  for (int k = 0; k < 3; k++) {
    ServerState* s = app::stateFor(srv[k].uid);
    pushSample(s, k * 13, tick + 100);
    s->lastOkMs = s->lastTryMs = g_millis;
  }
}

// ---- timeline helpers ---------------------------------------------------------
static void run(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 5) {
    g_millis += 5;
    liveUpdate();
    screens::checkAlerts();
    ui::loop();
  }
}
static void press(uint8_t id, int n = 1, uint32_t gap = 350) {
  for (int i = 0; i < n; i++) {
    g_lastAct = g_millis;
    inject(id, PRESS);
    run(gap);
  }
}
static void hold(uint8_t id, uint32_t ms) {  // auto-repeat like a held button
  g_lastAct = g_millis;
  inject(id, PRESS);
  for (uint32_t t = 0; t < ms; t += 80) {
    run(80);
    g_lastAct = g_millis;
    inject(id, REPEAT);
  }
}

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : ".";
  char path[512];
  snprintf(path, sizeof path, "%s/frames.bin", out);
  framesOut = fopen(path, "wb");
  snprintf(path, sizeof path, "%s/captions.tsv", out);
  captionsOut = fopen(path, "w");
  if (!framesOut || !captionsOut) return 1;
  srand(7);

  recording = false;
  app::begin();
  gfx::begin(160);
  ui::begin(screens::home());
  screens::setupScreensaver();
  g_millis = 100000;

  const char* hosts[3] = {"gpu-box.local", "nas.local", "web.example.com"};
  const char* json[3] = {GPU_BOX, NAS, WEB};
  for (int k = 0; k < 3; k++) {
    strlcpy(srv[k].host, hosts[k], sizeof srv[k].host);
    srv[k].port = 9876;
    app::addServer(srv[k]);
    srv[k] = app::servers[k];  // with its uid
  }
  strlcpy(site[0].url, "https://example.com/", sizeof site[0].url);
  strlcpy(site[1].url, "http://192.168.1.5:8123", sizeof site[1].url);
  strlcpy(site[1].name, "Home Assistant", sizeof site[1].name);
  for (int k = 0; k < 2; k++) {
    app::addSite(site[k]);
    site[k] = app::sites[k];
  }
  {
    app::Guard g;
    for (int k = 0; k < 3; k++) {
      ServerState* s = app::stateFor(srv[k].uid);
      load(s, json[k]);
      for (int t = 0; t < HISTORY_LEN; t++) pushSample(s, k * 13, t);
    }
    for (int k = 0; k < 2; k++) {
      SiteState* x = app::siteStateFor(site[k].uid);
      x->hasData = x->up = true;
      x->code = 200;
      x->ms = k ? 38 : 182;
      x->lastTryMs = g_millis - 20000;
      x->changedMs = g_millis - (k ? 86400000UL : 7200000UL);
      for (int i = 0; i < HISTORY_LEN; i++) x->hist[i] = k ? 30 + rand() % 25 : 150 + (i * 37) % 120 + (i > 70 && i < 76 ? 400 : 0);
      x->count = HISTORY_LEN;
    }
  }
  run(200);
  pausedTotal = g_millis;
  recording = true;

  // Home list
  caption("Home: servers and websites");
  run(1800);
  press(DOWN, 4, 450);
  press(UP, 4, 250);
  // Overview of everything
  caption("Overview");
  press(OK);
  run(2600);
  press(LEFT);
  // GPU server dashboard
  press(DOWN, 1, 300);
  caption("Server dashboard");
  press(OK);
  run(2600);
  caption("History: CPU, RAM, GPU, network");
  press(RIGHT);
  run(4000);
  caption("GPU usage, VRAM, temperature, power");
  press(RIGHT);
  run(4500);
  caption("Docker containers");
  press(RIGHT);
  press(DOWN, 3, 450);
  run(800);
  caption("Container details");
  press(OK);
  run(2200);
  press(LEFT);
  press(UP, 3, 200);
  caption("System details");
  press(RIGHT);
  press(DOWN, 4, 400);
  run(1200);
  press(LEFT, 4, 250);
  run(300);

  // A container starts crash-looping on the NAS: the alert pops up
  ui::popToRoot();
  run(600);
  {
    app::Guard g;
    ServerState* s = app::stateFor(srv[1].uid);
    ContainerInfo& c = s->data.containers[2];
    c.state = CS_RESTARTING;
    c.problem = true;
    strlcpy(c.status, "Restarting (1) 4 seconds ago", sizeof c.status);
    s->data.cProblems = 1;
    s->data.cRunning = 3;
    alerts::evaluateServer(srv[1], *s);
  }
  caption("Alert: a container is crash-looping");
  run(3500);
  caption("Home marks the server with a problem");
  press(OK);
  run(2200);

  // Website check
  caption("Website check: status and response time");
  ui::popToRoot();
  run(100);
  screens::homeSelectSite(0);
  run(400);
  press(OK);
  run(3200);
  press(LEFT);

  // Clock screensaver after a while without button presses
  pause();
  run(app::clockMs() + 2000);
  resume();
  caption("Clock screensaver when idle");
  run(3500);
  press(OK);  // wakes up
  run(600);

  // Games
  auto game = [](int k) {
    ui::popToRoot();
    run(50);
    screens::openGames();
    run(50);
    for (int i = 0; i < 15; i++) {
      inject(UP, REPEAT);
      run(10);
    }
    press(DOWN, k, 120);
  };
  caption("11 built-in games");
  game(0);
  press(DOWN, 10, 140);
  press(UP, 10, 60);
  // Pool against the CPU
  caption("8-ball pool vs the CPU");
  press(DOWN, 10, 40);
  press(OK);
  run(1200);
  press(UP);  // hides the hint
  run(600);
  press(OK);  // power bar
  run(450);
  press(OK);  // shoot
  run(7500);
  // Sudoku: move around and enter a number
  caption("Sudoku: a new puzzle every game");
  game(8);
  press(OK);
  run(700);
  press(LEFT, 2, 400);
  press(OK, 1, 600);  // an empty cell: the number picker opens
  press(UP, 4, 350);
  run(800);
  press(LEFT, 1, 500);  // back without placing it
  press(RIGHT, 3, 250);
  run(800);
  // Minesweeper: the first cell opens an area, then a flag and a few more cells
  caption("Minesweeper");
  game(9);
  press(OK);
  run(700);
  press(OK, 1, 1200);
  press(LEFT, 6, 200);  // onto a closed cell
  g_lastAct = g_millis;
  inject(OK, LONG);  // hold OK: flag
  run(1200);
  press(DOWN, 2, 200);
  g_lastAct = g_millis;
  inject(OK, LONG);
  run(1500);
  caption("");

  fclose(framesOut);
  fclose(captionsOut);
  return 0;
}
