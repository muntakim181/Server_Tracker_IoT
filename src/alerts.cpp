#include "alerts.h"
#include <Arduino.h>
#include <math.h>
#include "app.h"
#include "notify.h"

namespace alerts {
namespace {

const int QUEUE_LEN = 6;
Event queue[QUEUE_LEN];  // new alerts waiting for the screen
int qHead = 0, qCount = 0;
Event logBuf[ALERT_LOG_LEN];
int logHead = 0, logN = 0;

void record(bool isSite, uint32_t uid, uint8_t bit, bool recovered, const char* who, const char* what,
            bool toPhone = true) {
  Event e;
  e.ms = millis();
  e.isSite = isSite;
  e.uid = uid;
  e.bit = bit;
  e.recovered = recovered;
  strlcpy(e.who, who, sizeof(e.who));
  strlcpy(e.what, what, sizeof(e.what));

  logBuf[logHead] = e;
  logHead = (logHead + 1) % ALERT_LOG_LEN;
  if (logN < ALERT_LOG_LEN) logN++;

  if (!recovered) {
    if (qCount == QUEUE_LEN) {  // full: drop the oldest
      qHead = (qHead + 1) % QUEUE_LEN;
      qCount--;
    }
    queue[(qHead + qCount) % QUEUE_LEN] = e;
    qCount++;
  }

  const Settings& st = app::settings;
  if (toPhone && st.notifyOn && (!recovered || st.notifyRecovered)) {
    char title[48];
    snprintf(title, sizeof(title), "%s %s", recovered ? "OK:" : "ALERT:", who);
    notify::enqueue(title, what, !recovered);
  }
}

// Sets or clears `bit`, recording the change. `on` = condition is true now.
void update(bool isSite, uint32_t uid, uint8_t& bits, uint8_t bit, bool on, const char* who, const char* onText,
            const char* offText) {
  bool was = bits & bit;
  if (on == was) return;
  if (on)
    bits |= bit;
  else
    bits &= ~bit;
  record(isSite, uid, bit, !on, who, on ? onText : offText);
}

int pct(uint32_t used, uint32_t total) { return total ? (int)(100ULL * used / total) : 0; }

}  // namespace

void evaluateServer(const ServerConfig& c, ServerState& s) {
  const Settings& st = app::settings;
  char nameBuf[16], who[21], on[40], off[40];
  strlcpy(who, app::displayName(c, nameBuf, sizeof(nameBuf)), sizeof(who));

  if (!st.alertsOn) {  // everything off: forget active conditions quietly
    s.alerts = 0;
    s.cpuHigh = s.ramHigh = s.gpuHot = 0;
    return;
  }

  // Offline
  bool offline = !s.online && s.failures >= OFFLINE_AFTER_FAILURES;
  if (st.alertOffline) {
    snprintf(on, sizeof(on), "Offline (%.28s)", s.err[0] ? s.err : "no reply");
    update(false, s.uid, s.alerts, AL_OFFLINE, offline, who, on, "Back online");
  } else {
    s.alerts &= ~AL_OFFLINE;
  }
  if (!s.online || !s.hasData) return;  // the rest needs fresh data

  const ServerData& d = s.data;
  // CPU: must stay high for 3 checks in a row (short spikes are normal)
  uint8_t lim = opts::LIMIT[st.cpuIdx];
  if (lim) {
    if (d.cpu >= lim) {
      if (s.cpuHigh < 255) s.cpuHigh++;
    } else {
      s.cpuHigh = 0;
    }
    bool high = (s.alerts & AL_CPU) ? d.cpu >= lim - 5 : s.cpuHigh >= 3;
    snprintf(on, sizeof(on), "CPU %.0f%% (limit %u%%)", d.cpu, lim);
    snprintf(off, sizeof(off), "CPU back to %.0f%%", d.cpu);
    update(false, s.uid, s.alerts, AL_CPU, high, who, on, off);
  } else {
    s.alerts &= ~AL_CPU;
  }

  // RAM: 2 checks in a row
  lim = opts::LIMIT[st.ramIdx];
  if (lim) {
    int r = pct(d.memUsedMB, d.memTotalMB);
    if (r >= lim) {
      if (s.ramHigh < 255) s.ramHigh++;
    } else {
      s.ramHigh = 0;
    }
    bool high = (s.alerts & AL_RAM) ? r >= lim - 3 : s.ramHigh >= 2;
    snprintf(on, sizeof(on), "RAM %d%% (limit %u%%)", r, lim);
    snprintf(off, sizeof(off), "RAM back to %d%%", r);
    update(false, s.uid, s.alerts, AL_RAM, high, who, on, off);
  } else {
    s.alerts &= ~AL_RAM;
  }

  // Disk: the fullest disk
  lim = opts::LIMIT[st.diskIdx];
  if (lim && d.nDisks) {
    int worst = 0, wi = 0;
    for (int i = 0; i < d.nDisks; i++) {
      int p = pct(d.disks[i].usedMB, d.disks[i].totalMB);
      if (p > worst) {
        worst = p;
        wi = i;
      }
    }
    bool full = (s.alerts & AL_DISK) ? worst >= lim - 2 : worst >= lim;
    snprintf(on, sizeof(on), "Disk %.12s %d%% full", d.disks[wi].mount, worst);
    snprintf(off, sizeof(off), "Disk back to %d%%", worst);
    update(false, s.uid, s.alerts, AL_DISK, full, who, on, off);
  } else {
    s.alerts &= ~AL_DISK;
  }

  // GPU: the hottest one, 2 checks in a row
  lim = opts::GPU_TEMP[st.gpuTempIdx];
  float hot = NAN;
  int hi = 0;
  for (int i = 0; i < d.nGpus; i++)
    if (!isnan(d.gpus[i].temp) && (isnan(hot) || d.gpus[i].temp > hot)) {
      hot = d.gpus[i].temp;
      hi = i;
    }
  if (lim && !isnan(hot)) {
    if (hot >= lim) {
      if (s.gpuHot < 255) s.gpuHot++;
    } else {
      s.gpuHot = 0;
    }
    bool high = (s.alerts & AL_GPU) ? hot >= lim - 5 : s.gpuHot >= 2;
    snprintf(on, sizeof(on), "%.16s %.0fC (limit %uC)", d.gpus[hi].name, hot, lim);
    snprintf(off, sizeof(off), "GPU cooled to %.0fC", hot);
    update(false, s.uid, s.alerts, AL_GPU, high, who, on, off);
  } else {
    s.alerts &= ~AL_GPU;
    s.gpuHot = 0;
  }

  // Containers that need attention. Alerts again if more of them break.
  if (st.alertDocker && d.dockerOk) {
    bool bad = d.cProblems > 0;
    if (bad && (s.alerts & AL_DOCKER) && d.cProblems > s.lastProblems) s.alerts &= ~AL_DOCKER;  // re-alert
    if (bad) {
      const ContainerInfo* first = nullptr;
      for (int i = 0; i < d.nContainers && !first; i++)
        if (d.containers[i].problem) first = &d.containers[i];
      const char* why = "problem";
      if (first) {
        if (first->state == CS_RESTARTING) why = "restarting";
        else if (first->state == CS_DEAD) why = "dead";
        else if (first->health == CH_UNHEALTHY) why = "unhealthy";
        else if (first->state == CS_EXITED) why = "crashed";
      }
      if (d.cProblems == 1 && first)
        snprintf(on, sizeof(on), "%.24s %s", first->name, why);
      else
        snprintf(on, sizeof(on), "%u containers need attention", d.cProblems);
    }
    update(false, s.uid, s.alerts, AL_DOCKER, bad, who, on, "Containers OK again");
    s.lastProblems = d.cProblems;
  } else {
    s.alerts &= ~AL_DOCKER;
  }
}

void evaluateSite(const SiteConfig& c, SiteState& s) {
  const Settings& st = app::settings;
  if (!st.alertsOn || !st.alertSites) {
    s.alerts = 0;
    return;
  }
  char nameBuf[24], who[21], on[40];
  strlcpy(who, app::siteName(c, nameBuf, sizeof(nameBuf)), sizeof(who));
  bool down = !s.up && s.failures >= SITE_DOWN_AFTER_FAILURES;
  if (s.code > 0)
    snprintf(on, sizeof(on), "Website down (HTTP %d)", s.code);
  else
    snprintf(on, sizeof(on), "Website down (%s)", s.err[0] ? s.err : "no reply");
  update(true, s.uid, s.alerts, AL_DOWN, down, who, on, "Website up again");
}

bool takeNew(Event& e) {
  app::Guard g;
  if (!qCount) return false;
  e = queue[qHead];
  qHead = (qHead + 1) % QUEUE_LEN;
  qCount--;
  return true;
}

void raiseTest() {
  app::Guard g;
  record(false, 0, 0, false, "Test", "This is what an alert looks like", false);  // stays on the device
}

int logCount() { return logN; }

bool logAt(int i, Event& e) {
  if (i < 0 || i >= logN) return false;
  e = logBuf[(logHead - 1 - i + ALERT_LOG_LEN) % ALERT_LOG_LEN];
  return true;
}

Summary summary() {
  Summary r = {0, 0, 0, 0};
  for (int i = 0; i < app::serverCount; i++) {
    ServerState* s = app::stateFor(app::servers[i].uid);
    r.total++;
    if (!s || (!s->hasData && s->lastTryMs == 0))
      r.pending++;
    else if (!s->online || s->alerts || (s->hasData && s->data.cProblems))
      r.problems++;
    else
      r.ok++;
  }
  for (int i = 0; i < app::siteCount; i++) {
    SiteState* s = app::siteStateFor(app::sites[i].uid);
    r.total++;
    if (!s || !s->hasData)
      r.pending++;
    else if (!s->up)
      r.problems++;
    else
      r.ok++;
  }
  return r;
}

}  // namespace alerts

// ---------------------------------------------------------------------------
namespace buzzer {
namespace {
int8_t step = -1;  // position in the beep pattern, -1 = quiet
uint32_t stepMs = 0;
const uint16_t PATTERN_MS[] = {110, 90, 110, 90, 220};  // on, off, on, off, on
const int PATTERN_N = sizeof(PATTERN_MS) / sizeof(PATTERN_MS[0]);
const uint16_t FREQ = 2700;  // loudest for most small buzzers
}  // namespace

void begin() {
#if PIN_BUZZER >= 0
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
#endif
}

void alert() {
#if PIN_BUZZER >= 0
  if (!app::settings.beepOn) return;
  step = 0;
  stepMs = millis();
  tone(PIN_BUZZER, FREQ);
#endif
}

void loop() {
#if PIN_BUZZER >= 0
  if (step < 0 || millis() - stepMs < PATTERN_MS[step]) return;
  step++;
  stepMs = millis();
  if (step >= PATTERN_N) {
    step = -1;
    noTone(PIN_BUZZER);
    digitalWrite(PIN_BUZZER, LOW);
    return;
  }
  if (step % 2)
    noTone(PIN_BUZZER);
  else
    tone(PIN_BUZZER, FREQ);
#endif
}

}  // namespace buzzer
