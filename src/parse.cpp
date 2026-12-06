#include "parse.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void copyStr(char* dst, size_t n, const char* src) {
  if (!src) src = "";
  strncpy(dst, src, n - 1);
  dst[n - 1] = '\0';
}

static uint8_t stateFrom(const char* s) {
  if (!s) return CS_UNKNOWN;
  if (!strcmp(s, "running")) return CS_RUNNING;
  if (!strcmp(s, "restarting")) return CS_RESTARTING;
  if (!strcmp(s, "paused")) return CS_PAUSED;
  if (!strcmp(s, "exited")) return CS_EXITED;
  if (!strcmp(s, "created")) return CS_CREATED;
  if (!strcmp(s, "dead")) return CS_DEAD;
  if (!strcmp(s, "removing")) return CS_REMOVING;
  return CS_UNKNOWN;
}

static uint8_t healthFrom(const char* s) {
  if (!s) return CH_NONE;
  if (!strcmp(s, "healthy")) return CH_HEALTHY;
  if (!strcmp(s, "unhealthy")) return CH_UNHEALTHY;
  if (!strcmp(s, "starting")) return CH_STARTING;
  return CH_NONE;
}

static uint32_t u32(JsonVariantConst v) {
  double d = v | 0.0;
  if (d < 0) return 0;
  if (d > 4294967295.0) return 4294967295UL;
  return (uint32_t)d;
}

bool parseSummary(JsonVariantConst r, ServerData& d, char* err, size_t errLen) {
  if (!r.is<JsonObjectConst>()) {
    snprintf(err, errLen, "Not an agent reply");
    return false;
  }
  int v = r["v"] | 0;
  if (v != 1) {
    snprintf(err, errLen, v ? "Agent API v%d" : "Not an agent reply", v);
    return false;
  }

  memset(&d, 0, sizeof(d));
  copyStr(d.host, sizeof(d.host), r["name"] | "");
  copyStr(d.os, sizeof(d.os), r["os"] | "");
  copyStr(d.kernel, sizeof(d.kernel), r["kernel"] | "");
  copyStr(d.agentVer, sizeof(d.agentVer), r["agent"] | "");
  d.uptimeS = u32(r["up"]);
  d.cpu = r["cpu"] | 0.0f;
  d.cores = r["cores"] | 0;
  for (int i = 0; i < 3; i++) d.load[i] = r["load"][i] | 0.0f;
  d.memUsedMB = u32(r["mem"][0]);
  d.memTotalMB = u32(r["mem"][1]);
  d.swapUsedMB = u32(r["swap"][0]);
  d.swapTotalMB = u32(r["swap"][1]);
  d.rxBps = u32(r["net"][0]);
  d.txBps = u32(r["net"][1]);
  d.temp = r["temp"].is<float>() ? r["temp"].as<float>() : NAN;

  for (JsonObjectConst disk : r["disks"].as<JsonArrayConst>()) {
    if (d.nDisks >= MAX_DISKS) break;
    DiskInfo& o = d.disks[d.nDisks++];
    copyStr(o.mount, sizeof(o.mount), disk["m"] | "");
    o.usedMB = u32(disk["u"]);
    o.totalMB = u32(disk["t"]);
  }

  for (JsonObjectConst g : r["gpus"].as<JsonArrayConst>()) {  // agent 1.2+
    if (d.nGpus >= MAX_GPUS) break;
    GpuInfo& o = d.gpus[d.nGpus++];
    copyStr(o.name, sizeof(o.name), g["n"] | "GPU");
    o.util = g["u"].is<float>() ? g["u"].as<float>() : -1.0f;
    o.memUsedMB = u32(g["mu"]);
    o.memTotalMB = u32(g["mt"]);
    o.temp = g["t"].is<float>() ? g["t"].as<float>() : NAN;
    o.powerW = g["p"].is<float>() ? g["p"].as<float>() : NAN;
  }

  JsonObjectConst dk = r["docker"];
  d.dockerOk = dk["ok"] | false;
  copyStr(d.dockerErr, sizeof(d.dockerErr), dk["err"] | "");
  copyStr(d.dockerVer, sizeof(d.dockerVer), dk["ver"] | "");
  d.cRunning = dk["run"] | 0;
  d.cTotal = dk["total"] | 0;
  d.cProblems = dk["bad"] | 0;
  d.control = r["ctl"] | false;  // agent 1.1+: start/stop/restart allowed

  for (JsonObjectConst c : dk["c"].as<JsonArrayConst>()) {
    if (d.nContainers >= MAX_CONTAINERS) break;
    ContainerInfo& o = d.containers[d.nContainers++];
    copyStr(o.name, sizeof(o.name), c["n"] | "?");
    copyStr(o.image, sizeof(o.image), c["i"] | "");
    copyStr(o.status, sizeof(o.status), c["st"] | "");
    copyStr(o.project, sizeof(o.project), c["p"] | "");
    o.state = stateFrom(c["s"] | "");
    o.health = healthFrom(c["h"] | "");
    o.exitCode = c["x"].is<int>() ? (int16_t)c["x"].as<int>() : (int16_t)EXIT_NONE;
    o.cpu = c["cpu"].is<float>() ? c["cpu"].as<float>() : -1.0f;
    o.memMB = c["mem"].is<float>() ? c["mem"].as<float>() : -1.0f;
    o.limMB = c["lim"] | 0.0f;
    o.problem = c["b"] | false;  // the agent decides what needs attention
  }
  err[0] = '\0';
  return true;
}
