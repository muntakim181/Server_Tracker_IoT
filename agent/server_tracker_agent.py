#!/usr/bin/env python3
"""Server Tracker agent.

Serves this host's resource usage and Docker container status as compact JSON
for the ESP32-C3 Server Tracker. Standard library only (Python 3.8+), Linux.

Endpoints
  GET /health           -> {"ok": true}            (no token needed)
  GET /api/v1/summary   -> full snapshot           (token needed if AGENT_TOKEN set)
      ?max=N            -> include at most N containers (problems are listed first)
  POST /api/v1/containers/<name>/<start|stop|restart>
                        -> container control; only when AGENT_ALLOW_CONTROL=1 AND
                           AGENT_TOKEN is set (the token is always required for it)

Configuration (environment variables)
  AGENT_PORT      listen port                     (default 9876)
  AGENT_BIND      listen address                  (default 0.0.0.0)
  AGENT_TOKEN     shared secret; device sends "Authorization: Bearer <token>"
  AGENT_ALLOW_CONTROL  1 = allow start/stop/restart from the device (needs AGENT_TOKEN)
  AGENT_INTERVAL  seconds between samples         (default 3)
  AGENT_NAME      display name                    (default: host name)
  AGENT_DISKS     comma separated host paths      (default "/")
  AGENT_NET_IFACES comma separated interfaces to count (default: all non-virtual)
  AGENT_GPU       auto (default) / off. NVIDIA GPUs are read with nvidia-smi, AMD GPUs
                  from /sys/class/drm (amdgpu driver).
  HOST_PROC / HOST_SYS / HOST_ROOT   where the host's /proc, /sys and / are mounted
                  when the agent runs in a container (host /etc is read from HOST_ROOT)
  DOCKER_HOST     unix:///var/run/docker.sock (default) or tcp://host:port
"""

import hmac
import http.client
import http.server
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from urllib.parse import parse_qs, urlparse

VERSION = "1.2.0"
API_VERSION = 1


def env(name, default=""):
    value = os.environ.get(name, "")
    return value if value != "" else default


PROC = env("HOST_PROC", "/proc")
SYS = env("HOST_SYS", "/sys")
ROOT = env("HOST_ROOT", "/")
ETC = env("HOST_ETC", os.path.join(ROOT, "etc") if ROOT != "/" else "")
PORT = int(env("AGENT_PORT", "9876"))
BIND = env("AGENT_BIND", "0.0.0.0")
TOKEN = env("AGENT_TOKEN", "")
INTERVAL = max(1.0, float(env("AGENT_INTERVAL", "3")))
NAME = env("AGENT_NAME", "")
DISKS = [d.strip() for d in env("AGENT_DISKS", "/").split(",") if d.strip()]
NET_IFACES = [i.strip() for i in env("AGENT_NET_IFACES", "").split(",") if i.strip()]
DOCKER_HOST = env("DOCKER_HOST", "unix:///var/run/docker.sock")
DEBUG = env("AGENT_DEBUG", "0") == "1"
GPU_MODE = env("AGENT_GPU", "auto").lower()
MAX_GPUS = 4
ALLOW_CONTROL = env("AGENT_ALLOW_CONTROL", "0") == "1"
# Control changes things on the server: never without a token.
CONTROL_ENABLED = ALLOW_CONTROL and bool(TOKEN)
CONTROL_RE = re.compile(r"^/api/v1/containers/([A-Za-z0-9][A-Za-z0-9_.-]{0,127})/(start|stop|restart)$")

VIRTUAL_IFACE_PREFIXES = (
    "lo", "veth", "docker", "br-", "virbr", "cni", "flannel", "cali", "kube",
    "tunl", "vxlan", "weave", "podman", "lxc", "vnet", "dummy",
)


def log(*args):
    print(time.strftime("%Y-%m-%d %H:%M:%S"), *args, file=sys.stderr, flush=True)


def ascii_text(value, limit=64):
    """The device font is ASCII only; keep strings short and printable."""
    text = str(value or "")
    text = text.encode("ascii", "replace").decode("ascii")
    text = "".join(ch if 32 <= ord(ch) < 127 else "?" for ch in text)
    return text[:limit]


def host_file(path):
    """`path` lives under a mounted host root: re-root an absolute symlink
    (e.g. /etc/os-release -> /usr/lib/os-release) so it doesn't escape to our own filesystem."""
    try:
        target = os.readlink(path)
    except OSError:
        return path
    if os.path.isabs(target) and ROOT != "/" and path.startswith(ROOT):
        return os.path.join(ROOT, target.lstrip("/"))
    return path


def read_text(path):
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return None


# --------------------------------------------------------------------------
# Host metrics
# --------------------------------------------------------------------------

def read_cpu_times():
    text = read_text(os.path.join(PROC, "stat")) or ""
    total = idle = None
    cores = 0
    for line in text.splitlines():
        if line.startswith("cpu "):
            parts = [int(x) for x in line.split()[1:]]
            parts += [0] * (8 - len(parts))
            # user nice system idle iowait irq softirq steal (guest is already in user)
            total = sum(parts[:8])
            idle = parts[3] + parts[4]
        elif re.match(r"cpu\d+ ", line):
            cores += 1
    return total, idle, cores or (os.cpu_count() or 1)


def read_meminfo():
    info = {}
    for line in (read_text(os.path.join(PROC, "meminfo")) or "").splitlines():
        key, _, rest = line.partition(":")
        fields = rest.split()
        if fields:
            info[key] = int(fields[0])  # kB
    total = info.get("MemTotal", 0)
    avail = info.get("MemAvailable", info.get("MemFree", 0) + info.get("Cached", 0))
    swap_total = info.get("SwapTotal", 0)
    swap_free = info.get("SwapFree", 0)
    return {
        "total_b": total * 1024,
        "mem": [max(0, total - avail) // 1024, total // 1024],
        "swap": [max(0, swap_total - swap_free) // 1024, swap_total // 1024],
    }


def read_loadavg():
    parts = (read_text(os.path.join(PROC, "loadavg")) or "0 0 0").split()
    try:
        return [round(float(x), 2) for x in parts[:3]]
    except ValueError:
        return [0.0, 0.0, 0.0]


def read_uptime():
    try:
        return int(float((read_text(os.path.join(PROC, "uptime")) or "0").split()[0]))
    except (ValueError, IndexError):
        return 0


def read_net_bytes():
    # /proc/1/net/dev is the host network namespace even when the agent runs in a
    # container with its own network; fall back to our own namespace.
    text = read_text(os.path.join(PROC, "1", "net", "dev")) or read_text(os.path.join(PROC, "net", "dev")) or ""
    rx = tx = 0
    for line in text.splitlines()[2:]:
        name, _, data = line.partition(":")
        name = name.strip()
        if NET_IFACES:
            if name not in NET_IFACES:
                continue
        elif name.startswith(VIRTUAL_IFACE_PREFIXES):
            continue
        fields = data.split()
        if len(fields) >= 9:
            rx += int(fields[0])
            tx += int(fields[8])
    return rx, tx


def read_temperature():
    preferred, others = [], []
    base = os.path.join(SYS, "class", "thermal")
    try:
        zones = sorted(z for z in os.listdir(base) if z.startswith("thermal_zone"))
    except OSError:
        zones = []
    for zone in zones:
        raw = read_text(os.path.join(base, zone, "temp"))
        kind = (read_text(os.path.join(base, zone, "type")) or "").strip().lower()
        try:
            value = int(raw.strip()) / 1000.0
        except (AttributeError, ValueError):
            continue
        if not 0 < value < 150:
            continue
        if any(k in kind for k in ("pkg", "cpu", "soc", "core", "k10", "zen")):
            preferred.append(value)
        else:
            others.append(value)
    if not preferred and not others:
        base = os.path.join(SYS, "class", "hwmon")
        try:
            mons = os.listdir(base)
        except OSError:
            mons = []
        for mon in mons:
            kind = (read_text(os.path.join(base, mon, "name")) or "").strip().lower()
            raw = read_text(os.path.join(base, mon, "temp1_input"))
            try:
                value = int(raw.strip()) / 1000.0
            except (AttributeError, ValueError):
                continue
            if not 0 < value < 150:
                continue
            if kind in ("coretemp", "k10temp", "zenpower", "cpu_thermal", "soc_thermal"):
                preferred.append(value)
            else:
                others.append(value)
    values = preferred or others
    return round(max(values), 1) if values else None


def read_disks():
    disks = []
    for host_path in DISKS:
        path = os.path.join(ROOT, host_path.lstrip("/")) if ROOT != "/" else host_path
        try:
            st = os.statvfs(path)
        except OSError:
            continue
        total = st.f_blocks * st.f_frsize
        free_for_users = st.f_bavail * st.f_frsize
        used = total - st.f_bfree * st.f_frsize
        if total <= 0:
            continue
        # Report like `df`: used / (used + available)
        disks.append({"m": ascii_text(host_path, 15), "u": used // 1048576,
                      "t": (used + free_for_users) // 1048576})
    return disks


def _num(text):
    try:
        return float(text)
    except (TypeError, ValueError):
        return None  # "[N/A]", "[Not Supported]", empty


def parse_nvidia_smi(text):
    """CSV rows: name, utilization %, memory used MiB, memory total MiB, temperature C, power W."""
    gpus = []
    for line in (text or "").splitlines():
        parts = [p.strip() for p in line.split(",")]
        if len(parts) < 6 or not parts[0]:
            continue
        util, used, total, temp, power = (_num(p) for p in parts[1:6])
        gpus.append({
            "n": ascii_text(parts[0].replace("NVIDIA ", "").replace("GeForce ", ""), 23),
            "u": round(util, 1) if util is not None else None,
            "mu": int(used) if used is not None else 0,
            "mt": int(total) if total is not None else 0,
            "t": round(temp, 1) if temp is not None else None,
            "p": round(power, 1) if power is not None else None,
        })
    return gpus[:MAX_GPUS]


NVIDIA_SMI = None


def read_nvidia():
    global NVIDIA_SMI
    if NVIDIA_SMI is None:
        NVIDIA_SMI = shutil.which("nvidia-smi") or ""
    if not NVIDIA_SMI:
        return []
    try:
        out = subprocess.run(
            [NVIDIA_SMI, "--query-gpu=name,utilization.gpu,memory.used,memory.total,temperature.gpu,power.draw",
             "--format=csv,noheader,nounits"],
            capture_output=True, text=True, timeout=4)
    except (OSError, subprocess.SubprocessError):
        return []
    return parse_nvidia_smi(out.stdout) if out.returncode == 0 else []


def read_amd():
    """amdgpu exposes busy %, VRAM and hwmon sensors in sysfs."""
    gpus = []
    base = os.path.join(SYS, "class", "drm")
    try:
        cards = sorted(c for c in os.listdir(base) if re.fullmatch(r"card\d+", c))
    except OSError:
        return gpus
    for card in cards:
        dev = os.path.join(base, card, "device")
        busy = read_text(os.path.join(dev, "gpu_busy_percent"))
        if busy is None:
            continue  # not an amdgpu card (or an output connector)
        def num(name):
            v = _num((read_text(os.path.join(dev, name)) or "").strip())
            return v or 0
        temp = power = None
        try:
            for mon in os.listdir(os.path.join(dev, "hwmon")):
                h = os.path.join(dev, "hwmon", mon)
                t = _num((read_text(os.path.join(h, "temp1_input")) or "").strip())
                p = _num((read_text(os.path.join(h, "power1_average")) or read_text(os.path.join(h, "power1_input")) or "").strip())
                if t is not None:
                    temp = round(t / 1000.0, 1)
                if p is not None:
                    power = round(p / 1e6, 1)
        except OSError:
            pass
        name = (read_text(os.path.join(dev, "product_name")) or "").strip() or "AMD GPU"
        gpus.append({"n": ascii_text(name.replace("AMD ", "").replace("Radeon ", "Radeon "), 23),
                     "u": _num(busy.strip()), "mu": int(num("mem_info_vram_used") // 1048576),
                     "mt": int(num("mem_info_vram_total") // 1048576), "t": temp, "p": power})
    return gpus[:MAX_GPUS]


def read_gpus():
    if GPU_MODE == "off":
        return []
    return (read_nvidia() + read_amd())[:MAX_GPUS]


def read_os_name():
    """Returns (pretty name, True if it came from the host's mounted /etc)."""
    candidates = [(host_file(os.path.join(ETC, "os-release")), True)] if ETC else []
    candidates.append(("/etc/os-release", not ETC and not os.path.exists("/.dockerenv")))
    for path, is_host in candidates:
        m = re.search(r'^PRETTY_NAME="?([^"\n]*)"?', read_text(path) or "", re.M)
        if m:
            return m.group(1), is_host
    return "", False


def read_hostname():
    if ETC:
        text = read_text(os.path.join(ETC, "hostname"))
        if text and text.strip():
            return text.strip()
    return socket.gethostname()


# --------------------------------------------------------------------------
# Docker
# --------------------------------------------------------------------------

class UnixHTTPConnection(http.client.HTTPConnection):
    def __init__(self, path, timeout):
        super().__init__("localhost", timeout=timeout)
        self.unix_path = path

    def connect(self):
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.settimeout(self.timeout)
        sock.connect(self.unix_path)
        self.sock = sock


class DockerError(Exception):
    pass


def docker_conn(timeout):
    if DOCKER_HOST.startswith("unix://"):
        return UnixHTTPConnection(DOCKER_HOST[len("unix://"):], timeout)
    if DOCKER_HOST.startswith("tcp://"):
        hostport = DOCKER_HOST[len("tcp://"):].rstrip("/")
        return http.client.HTTPConnection(hostport, timeout=timeout)
    raise DockerError("bad DOCKER_HOST")


def docker_post(path, timeout=30.0):
    """POST with an empty body; returns the HTTP status (204 done, 304 already, 404 unknown)."""
    conn = docker_conn(timeout)
    try:
        conn.request("POST", path, body=b"", headers={"Host": "docker", "Content-Length": "0"})
        resp = conn.getresponse()
        body = resp.read()
        message = ""
        try:
            message = json.loads(body).get("message", "") if body else ""
        except ValueError:
            pass
        return resp.status, ascii_text(message, 60)
    except (OSError, http.client.HTTPException) as exc:
        raise DockerError(ascii_text(exc, 30) or exc.__class__.__name__)
    finally:
        conn.close()


def docker_get(path, timeout=6.0):
    conn = docker_conn(timeout)
    try:
        conn.request("GET", path, headers={"Host": "docker", "Accept": "application/json"})
        resp = conn.getresponse()
        body = resp.read()
        if resp.status != 200:
            raise DockerError("HTTP %d" % resp.status)
        return json.loads(body)
    except (OSError, http.client.HTTPException, ValueError) as exc:
        if isinstance(exc, FileNotFoundError):
            raise DockerError("no docker socket")
        if isinstance(exc, PermissionError):
            raise DockerError("socket permission")
        if isinstance(exc, ConnectionRefusedError):
            raise DockerError("docker not running")
        raise DockerError(ascii_text(exc, 30) or exc.__class__.__name__)
    finally:
        conn.close()


def short_image(image):
    image = image or ""
    if image.startswith("sha256:"):
        return image[7:19]
    for prefix in ("docker.io/library/", "library/", "docker.io/"):
        if image.startswith(prefix):
            image = image[len(prefix):]
    return image


def parse_status(status):
    status = status or ""
    health = ""
    if "(healthy)" in status:
        health = "healthy"
    elif "(unhealthy)" in status:
        health = "unhealthy"
    elif "health: starting" in status:
        health = "starting"
    exit_code = None
    m = re.search(r"Exited \((-?\d+)\)", status)
    if m:
        exit_code = int(m.group(1))
    return health, exit_code


# Exit codes from a deliberate stop: 0 = clean, 130 = Ctrl-C, 143 = SIGTERM (docker stop).
CLEAN_EXIT_CODES = (None, 0, 130, 143)
RECENT_RE = re.compile(r"(second|minute|hour)s? ago")


def is_problem(c):
    """Needs attention now: crash looping, dead, unhealthy, or crashed in the last day.
    Containers that exited long ago are shown as stopped, not as problems."""
    if c["s"] in ("restarting", "dead") or c["h"] == "unhealthy":
        return True
    return c["s"] == "exited" and c["x"] not in CLEAN_EXIT_CODES and bool(RECENT_RE.search(c["st"]))


def sort_rank(c):
    if c["b"]:
        return 0
    if c["s"] == "running":
        return 1
    if c["s"] == "paused":
        return 2
    return 3


# --------------------------------------------------------------------------
# Collector
# --------------------------------------------------------------------------

class Collector:
    def __init__(self):
        self.lock = threading.Lock()
        self.snapshot = None
        self.snapshot_time = 0.0
        self.prev_cpu = None
        self.prev_net = None
        self.prev_ctr = {}
        self.info = None
        self.info_time = 0.0
        self.pool = ThreadPoolExecutor(max_workers=8)
        self.wake = threading.Event()

    def get(self):
        with self.lock:
            return self.snapshot, self.snapshot_time

    def refresh_soon(self):
        self.wake.set()

    def run(self):
        while True:
            started = time.monotonic()
            try:
                snap = self.collect()
                with self.lock:
                    self.snapshot = snap
                    self.snapshot_time = time.monotonic()
            except Exception as exc:  # keep serving the last good snapshot
                log("collect failed:", repr(exc))
            self.wake.wait(max(0.2, INTERVAL - (time.monotonic() - started)))
            self.wake.clear()

    # ----- host -----
    def cpu_percent(self):
        total, idle, cores = read_cpu_times()
        pct = 0.0
        if total is not None and self.prev_cpu:
            d_total = total - self.prev_cpu[0]
            d_idle = idle - self.prev_cpu[1]
            if d_total > 0:
                pct = max(0.0, min(100.0, 100.0 * (d_total - d_idle) / d_total))
        if total is not None:
            self.prev_cpu = (total, idle)
        return round(pct, 1), cores

    def net_rate(self):
        now = time.monotonic()
        rx, tx = read_net_bytes()
        rate = [0, 0]
        if self.prev_net:
            dt = now - self.prev_net[0]
            if dt > 0:
                rate = [max(0, int((rx - self.prev_net[1]) / dt)), max(0, int((tx - self.prev_net[2]) / dt))]
        self.prev_net = (now, rx, tx)
        return rate

    # ----- docker -----
    def docker_info(self):
        now = time.monotonic()
        if self.info is None or now - self.info_time > 60:
            self.info = docker_get("/info")
            self.info_time = now
        return self.info

    def container_stats(self, cid):
        try:
            return docker_get("/containers/%s/stats?stream=false&one-shot=true" % cid, timeout=8.0)
        except DockerError:
            return None

    def container_usage(self, cid, st, host_cores, host_mem_b):
        if not st:
            return None, None, 0
        cs = st.get("cpu_stats") or {}
        total = (cs.get("cpu_usage") or {}).get("total_usage")
        system = cs.get("system_cpu_usage")
        ncpu = cs.get("online_cpus") or len((cs.get("cpu_usage") or {}).get("percpu_usage") or []) or host_cores
        cpu = None
        pre = st.get("precpu_stats") or {}
        p_total = (pre.get("cpu_usage") or {}).get("total_usage")
        p_system = pre.get("system_cpu_usage")
        if not p_system or p_total is None:
            prev = self.prev_ctr.get(cid)
            p_total, p_system = prev if prev else (None, None)
        if total is not None and system:
            if p_total is not None and p_system and system > p_system and total >= p_total:
                cpu = round(100.0 * (total - p_total) / (system - p_system) * ncpu, 1)
            self.prev_ctr[cid] = (total, system)

        ms = st.get("memory_stats") or {}
        usage = ms.get("usage")
        mem = None
        lim = 0
        if usage is not None:
            s = ms.get("stats") or {}
            cache = s.get("inactive_file", s.get("total_inactive_file", s.get("cache", 0))) or 0
            used = usage - cache if cache < usage else usage
            mem = round(used / 1048576.0, 1)
            limit = ms.get("limit") or 0
            if limit and host_mem_b and limit < host_mem_b * 0.98:
                lim = round(limit / 1048576.0, 1)
        return cpu, mem, lim

    def docker_section(self, host_cores, host_mem_b):
        out = {"ok": False, "err": "", "ver": "", "run": 0, "total": 0, "bad": 0, "c": []}
        try:
            info = self.docker_info()
            raw = docker_get("/containers/json?all=1")
        except DockerError as exc:
            out["err"] = ascii_text(exc, 30)
            self.info = None
            return out, None
        out["ok"] = True
        out["ver"] = ascii_text(info.get("ServerVersion", ""), 15)

        running_ids = [c["Id"] for c in raw if c.get("State") == "running"]
        stats = dict(zip(running_ids, self.pool.map(self.container_stats, running_ids)))
        for gone in set(self.prev_ctr) - set(running_ids):
            self.prev_ctr.pop(gone, None)

        containers = []
        for c in raw:
            names = c.get("Names") or ["/" + c.get("Id", "")[:12]]
            health, exit_code = parse_status(c.get("Status"))
            labels = c.get("Labels") or {}
            item = {
                "n": ascii_text(names[0].lstrip("/"), 40),
                "i": ascii_text(short_image(c.get("Image")), 48),
                "s": ascii_text(c.get("State", ""), 12),
                "st": ascii_text(c.get("Status", ""), 40),
                "h": health,
                "x": exit_code,
                "p": ascii_text(labels.get("com.docker.compose.project", ""), 24),
                "cpu": None,
                "mem": None,
                "lim": 0,
            }
            if item["s"] == "running":
                item["cpu"], item["mem"], item["lim"] = self.container_usage(c["Id"], stats.get(c["Id"]), host_cores, host_mem_b)
            containers.append(item)

        for item in containers:
            item["b"] = is_problem(item)
        containers.sort(key=lambda c: (sort_rank(c), c["n"].lower()))
        out["c"] = containers
        out["total"] = len(containers)
        out["run"] = sum(1 for c in containers if c["s"] == "running")
        out["bad"] = sum(1 for c in containers if c["b"])
        return out, info

    def collect(self):
        cpu, cores = self.cpu_percent()
        mem = read_meminfo()
        docker, info = self.docker_section(cores, mem["total_b"])
        os_name, from_host = read_os_name()
        if info and not from_host and info.get("OperatingSystem"):
            os_name = info["OperatingSystem"]  # host OS as Docker sees it
        name = NAME or (info or {}).get("Name") or read_hostname()
        return {
            "v": API_VERSION,
            "agent": VERSION,
            "name": ascii_text(name, 31),
            "os": ascii_text(os_name, 39),
            "kernel": ascii_text(os.uname().release, 23),
            "up": read_uptime(),
            "cpu": cpu,
            "cores": cores,
            "load": read_loadavg(),
            "mem": mem["mem"],
            "swap": mem["swap"],
            "disks": read_disks(),
            "net": self.net_rate(),
            "temp": read_temperature(),
            "gpus": read_gpus(),
            "docker": docker,
        }


# --------------------------------------------------------------------------
# HTTP server
# --------------------------------------------------------------------------

COLLECTOR = Collector()


class Handler(http.server.BaseHTTPRequestHandler):
    server_version = "ServerTrackerAgent/" + VERSION
    sys_version = ""
    protocol_version = "HTTP/1.0"

    def log_message(self, fmt, *args):
        if DEBUG:
            log(self.address_string(), fmt % args)

    def send_json(self, code, payload):
        body = json.dumps(payload, separators=(",", ":")).encode("ascii")
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def authorized(self):
        if not TOKEN:
            return True
        supplied = self.headers.get("X-Agent-Token", "")
        auth = self.headers.get("Authorization", "")
        if auth.lower().startswith("bearer "):
            supplied = auth[7:].strip()
        return hmac.compare_digest(supplied.encode("utf-8"), TOKEN.encode("utf-8"))

    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/health":
            return self.send_json(200, {"ok": True, "agent": VERSION})
        if url.path not in ("/api/v1/summary", "/"):
            return self.send_json(404, {"error": "not found"})
        if not self.authorized():
            return self.send_json(401, {"error": "unauthorized"})
        snap, taken = COLLECTOR.get()
        if snap is None:
            return self.send_json(503, {"error": "starting"})
        out = dict(snap)
        docker = dict(snap["docker"])
        try:
            limit = int(parse_qs(url.query).get("max", ["100"])[0])
        except ValueError:
            limit = 100
        docker["c"] = docker["c"][:max(0, min(limit, 200))]
        out["docker"] = docker
        out["ctl"] = CONTROL_ENABLED
        out["age"] = round(time.monotonic() - taken, 1)
        return self.send_json(200, out)

    def do_POST(self):
        m = CONTROL_RE.match(urlparse(self.path).path)
        if not m:
            return self.send_json(404, {"error": "not found"})
        if not CONTROL_ENABLED:
            # Checked before the token so an open agent never accepts control.
            return self.send_json(403, {"error": "control disabled"})
        if not self.authorized():
            return self.send_json(401, {"error": "unauthorized"})
        name, action = m.group(1), m.group(2)
        query = "?t=10" if action in ("stop", "restart") else ""
        try:
            status, message = docker_post("/containers/%s/%s%s" % (name, action, query))
        except DockerError as exc:
            return self.send_json(502, {"error": "docker: %s" % exc})
        log("control: %s %s from %s -> %d" % (action, name, self.client_address[0], status))
        if status in (204, 304):
            COLLECTOR.refresh_soon()
            return self.send_json(200, {"ok": True, "changed": status == 204})
        if status == 404:
            return self.send_json(404, {"error": "no such container"})
        return self.send_json(502, {"error": message or "docker HTTP %d" % status})


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--once":
        COLLECTOR.collect()
        time.sleep(1.0)
        print(json.dumps(COLLECTOR.collect(), indent=2))
        return
    threading.Thread(target=COLLECTOR.run, name="collector", daemon=True).start()
    server = http.server.ThreadingHTTPServer((BIND, PORT), Handler)
    server.daemon_threads = True
    if ALLOW_CONTROL and not TOKEN:
        log("AGENT_ALLOW_CONTROL=1 ignored: set AGENT_TOKEN to allow container control")
    log("Server Tracker agent %s listening on %s:%d (token %s, control %s, disks %s)"
        % (VERSION, BIND, PORT, "on" if TOKEN else "off", "on" if CONTROL_ENABLED else "off", ",".join(DISKS)))
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
