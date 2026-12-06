#pragma once
#include <stdint.h>
#include <stddef.h>
#include "config.h"

// Saved per server (NVS). Keep the layout stable: it is stored as a blob.
struct ServerConfig {
  uint32_t uid;     // 0 = unused
  uint8_t ip[4];
  uint16_t port;
  char name[21];    // optional label; empty = use host name reported by the agent
  char token[65];   // optional AGENT_TOKEN
  char host[64];    // optional host name (DNS or name.local); when set it is used instead of ip
};

// Layout before host names were supported (firmware 1.0.0), for loading old saves.
#define SERVER_CONFIG_V1_SIZE 96

enum ContainerStateId : uint8_t {
  CS_UNKNOWN,
  CS_RUNNING,
  CS_RESTARTING,
  CS_PAUSED,
  CS_EXITED,
  CS_CREATED,
  CS_DEAD,
  CS_REMOVING,
};

enum ContainerHealthId : uint8_t { CH_NONE, CH_HEALTHY, CH_UNHEALTHY, CH_STARTING };

#define EXIT_NONE (-32768)

struct ContainerInfo {
  char name[28];
  char image[40];
  char status[32];   // Docker's status text, e.g. "Up 2 hours (healthy)"
  char project[20];  // compose project
  uint8_t state;     // ContainerStateId
  uint8_t health;    // ContainerHealthId
  int16_t exitCode;  // EXIT_NONE if not exited
  bool problem;      // needs attention (crash loop, unhealthy, recent crash)
  float cpu;         // percent of one core x cores (Docker convention); <0 = n/a
  float memMB;       // <0 = n/a
  float limMB;       // 0 = no limit
};

struct DiskInfo {
  char mount[16];
  uint32_t usedMB;
  uint32_t totalMB;
};

struct GpuInfo {
  char name[24];
  float util;         // percent, <0 = n/a
  uint32_t memUsedMB, memTotalMB;
  float temp;         // NAN if unknown
  float powerW;       // NAN if unknown
};

// One snapshot from the agent.
struct ServerData {
  char host[32];
  char os[40];
  char kernel[24];
  char agentVer[12];
  float cpu;
  uint16_t cores;
  float load[3];
  uint32_t memUsedMB, memTotalMB;
  uint32_t swapUsedMB, swapTotalMB;
  uint8_t nDisks;
  DiskInfo disks[MAX_DISKS];
  uint32_t rxBps, txBps;
  float temp;  // NAN if unknown
  uint32_t uptimeS;
  uint8_t nGpus;
  GpuInfo gpus[MAX_GPUS];

  bool dockerOk;
  char dockerErr[32];
  char dockerVer[16];
  uint16_t cRunning, cTotal, cProblems;
  bool control;         // the agent allows start/stop/restart
  uint8_t nContainers;  // listed (<= MAX_CONTAINERS)
  ContainerInfo containers[MAX_CONTAINERS];
};

#define HIST_GAP 0xFF      // no data for this sample (offline)
#define HIST_GAP16 0xFFFF

// Recent values for the graphs: one sample every HISTORY_STEP_MS, oldest overwritten.
struct History {
  uint8_t cpu[HISTORY_LEN];   // percent
  uint8_t ram[HISTORY_LEN];   // percent
  uint16_t net[HISTORY_LEN];  // rx + tx, KB/s
  uint8_t gpu[HISTORY_LEN];   // busiest GPU percent (HIST_GAP if none)
  uint8_t head;               // next write position
  uint8_t count;
  uint32_t lastMs;
};

// Sample i of `count` (0 = oldest) lives at this ring index.
inline int histIndex(uint8_t head, uint8_t count, int i) { return (head + HISTORY_LEN - count + i) % HISTORY_LEN; }

// Alert conditions (bit flags).
enum AlertBit : uint8_t {
  AL_OFFLINE = 1,
  AL_CPU = 2,
  AL_RAM = 4,
  AL_DISK = 8,
  AL_DOCKER = 16,
  AL_DOWN = 32,  // website down
  AL_GPU = 64,   // a GPU is too hot
};

// Live state per server slot (written by the poller, read by the UI under app::lock).
struct ServerState {
  uint32_t uid;        // 0 = free slot
  bool hasData;        // data holds a valid snapshot
  bool online;
  bool polling;
  bool forceRefresh;
  uint8_t failures;    // consecutive failed polls
  uint32_t lastOkMs;
  uint32_t lastTryMs;  // 0 = never
  char err[32];
  uint8_t alerts;        // AlertBit flags currently active
  uint8_t cpuHigh;       // consecutive polls above the CPU limit
  uint8_t ramHigh;
  uint8_t gpuHot;        // consecutive polls above the GPU temperature limit
  uint16_t lastProblems; // container problems at the last alert
  History hist;
  ServerData data;
};

// A website / URL to check (no agent needed). Saved as a blob.
struct SiteConfig {
  uint32_t uid;
  char name[21];   // optional label; empty = host part of the URL
  char url[100];   // http://... or https://...
};

struct SiteState {
  uint32_t uid;
  bool hasData;
  bool up;
  bool checking;
  bool forceRefresh;
  uint8_t failures;
  uint8_t alerts;
  int16_t code;      // HTTP status, 0 = no answer
  uint16_t ms;       // response time
  uint32_t lastTryMs, lastOkMs, changedMs;
  char err[24];
  uint16_t hist[HISTORY_LEN];  // response time in ms, HIST_GAP16 = down
  uint8_t head, count;
  uint32_t histMs;
};
