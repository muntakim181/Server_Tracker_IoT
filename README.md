# Server Tracker

<p align="center">
  <img src="docs/demo.gif" alt="Demo: server list, overview, a GPU server's dashboard with history graphs and GPU page, containers, an alert, a website check, the clock and two games" width="540">
</p>
<p align="center"><sub>Rendered from the real firmware screens in a PC simulator with sample servers
(<a href="tools/demo/">tools/demo</a>), not filmed from a device.</sub></p>
<p align="center">
  <img src="docs/photos/device-front.jpg" alt="The finished tracker on a perfboard: SH1106 OLED showing the clock screen (19:25, Sun 06 Dec 2026, All 1 OK) above five buttons in a cross layout" width="300">
  &nbsp;
  <img src="docs/photos/device-back.jpg" alt="Back of the perfboard: ESP32-C3 Super Mini with USB-C cable, hand-soldered wires to the display and buttons" width="300">
</p>
<p align="center"><sub>The real one: front with the clock screen, and the hand-wired back.</sub></p>

A small desk or pocket monitor for your servers. An **ESP32-C3 Super Mini**, a **1.3" SH1106 OLED**
and **5 buttons** show, for every server you add:

- **CPU, RAM, disk, load, network speed, temperature, uptime**
- **GPUs** (NVIDIA and AMD, if the server has one): usage, VRAM, temperature and power
- **Docker containers**: which are running, stopped, paused, restarting or unhealthy, with CPU and memory per container
- **Graphs** of CPU, RAM, GPU and network over the last ~30 minutes
- **Alerts** when a server goes offline, CPU/RAM/disk stays high, a GPU runs hot, a container crashes or a website goes down:
  the screen flashes, an optional buzzer beeps, and (if you want) your phone gets a notification
- **Website checks**: is a URL up, and how fast does it answer (no agent needed)
- **Start / stop / restart** containers from the device (opt-in on the agent)
- An **overview** of everything on one screen, and a **clock** screensaver with an "all OK" line

It also has a small **arcade** with eleven retro-style games for when everything is green.
It works on its own: no phone app or computer is needed after flashing. Firmware updates can
also be sent over WiFi.

Servers are added on the device by **IP address or host name** (`myserver.example.com`,
`raspberrypi.local`) plus a port. Up to 8 servers. It connects over WiFi. Everything, including
the WiFi password, is entered with the 5 buttons.

```
            WiFi / HTTP (port 9876)
 ┌────────┐ ─────────────────────────▶ ┌──────────────────────────────┐
 │ device │                            │ server A: agent container    │
 │ ESP32  │ ─────────────────────────▶ │  reads /proc + Docker socket │
 └────────┘                            └──────────────────────────────┘
             ──────────────────────▶   server B, cloud VM, Raspberry Pi ...
```

Contents: [Hardware](#hardware) · [Circuit](#circuit) · [Flash the firmware](#flash-the-firmware) ·
[Run the agent](#run-the-agent-on-each-server) · [First start](#first-start) ·
[Adding servers](#adding-servers) · [Controls](#controls) · [Screens](#screens) ·
[Settings](#settings) · [Alerts](#alerts) · [Website checks](#website-checks) ·
[GPUs](#gpus) · [Container control](#container-control) · [Clock](#clock) · [Phone alerts](#phone-alerts-optional) ·
[Wireless update](#wireless-update) · [Games](#games) · [Cloud servers](#monitoring-cloud-servers) · [Security](#security) ·
[Troubleshooting](#troubleshooting) · [Agent API](#agent-api) · [How it works](#how-it-works) ·
[Project layout](#project-layout) · [Demo GIF](#demo-gif) · [Credits](#credits)

---

## Hardware

| # | Part | Notes |
|---|---|---|
| 1 | ESP32-C3 Super Mini | ESP32-C3FN4, native USB-C, 2.4 GHz WiFi |
| 1 | SH1106 1.3" OLED, 128x64, **I2C** | 4 pins: SCL, SDA, VCC, GND; address 0x3C |
| 5 | Tactile push buttons | 6x6 or 12x12 mm, 4-pin |
| – | Breadboard or perfboard, jumper wires | **No resistors needed** (internal pull-ups) |
| 1 | USB-C cable | Power and programming |
| 1 | Buzzer (optional) | Small 3.3 V active or passive buzzer, for alert beeps |

The one in the [photos](docs/photos/) is built on a 5x7 cm perfboard: display and
buttons (UP on top, LEFT/OK/RIGHT in the middle, DOWN below) on the front, the Super Mini and
the wires on the back, so the USB-C port sticks out at the side.

## Circuit

![Circuit diagram](docs/circuit.svg)

| From | To | Wire |
|---|---|---|
| OLED **SDA** | GPIO8 | green |
| OLED **SCL** | GPIO9 | yellow |
| OLED **VCC** | **3V3** (not 5V) | red |
| OLED **GND** | GND | black |
| Button **UP** | GPIO3 ↔ GND | |
| Button **DOWN** | GPIO4 ↔ GND | |
| Button **LEFT** | GPIO5 ↔ GND | |
| Button **RIGHT** | GPIO6 ↔ GND | |
| Button **OK** | GPIO7 ↔ GND | |
| Buzzer **+** (optional) | GPIO10 | |
| Buzzer **−** (optional) | GND | |

**4-pin buttons:** the two legs on each side of the button are always connected. Use two
**diagonal** legs: one to the GPIO, the other to GND.

```
   leg1 ●───────● leg2      leg1-leg2 always connected
        │  [ ]  │           leg3-leg4 always connected
   leg3 ●───────● leg4      pressing joins the pairs → use leg1 + leg4
```

Notes:
- All grounds are connected together (board GND, OLED GND, one leg of every button).
- Pins are read with `INPUT_PULLUP`: released = HIGH, pressed = LOW.
- Don't put buttons on GPIO2, GPIO8 or GPIO9: they are boot (strapping) pins.
- GPIO9 is also the board's **BOOT** button, and many Super Minis have a small LED on GPIO8. Both
  share the I2C lines; this is harmless, and the LED may flicker with display traffic.
- Pin positions in the diagram follow the common Super Mini layout. Check the labels printed on your board.
- More detail: [ESP32-C3 SuperMini SH1106 Wiring.md](ESP32-C3%20SuperMini%20SH1106%20Wiring.md).
  The diagram is generated by [docs/make_circuit.py](docs/make_circuit.py).

## Flash the firmware

1. Install **VS Code** with the **PlatformIO** extension.
2. Open this folder, connect the board with USB-C and click **Upload** (→ in the status bar),
   or run `pio run -t upload`.
3. If the upload doesn't start, hold **BOOT**, tap **RESET**, release BOOT, and upload again.

The libraries (U8g2, ArduinoJson) are downloaded automatically. Settings, WiFi and servers are
kept when you flash a new version.

Firmware 1.3 changed the partition table to make room for wireless updates. The first upload of
1.3 must be over USB; after that you can also update over WiFi (see
[Wireless update](#wireless-update)).

## Run the agent on each server

The device doesn't log into your servers. Each server runs a tiny **agent**: one Python file,
standard library only, in [agent/](agent/). It reads system numbers from `/proc` and the
container list from the Docker socket, and serves a compact JSON summary on port **9876**.
It is **read-only** unless you turn on [container control](#container-control).

### With Docker (recommended)

Copy the `agent/` folder to the server, then:

```sh
cd agent
docker compose up -d --build
curl http://localhost:9876/api/v1/summary      # should print JSON
```

It restarts automatically with Docker. To update it after changing the files, run the same
`docker compose up -d --build` again.

### Without Docker (systemd)

```sh
sudo cp agent/server_tracker_agent.py /usr/local/bin/
sudo cp agent/server-tracker-agent.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now server-tracker-agent
```

### Agent settings

Edit the `environment:` section of `agent/docker-compose.yml`, or the `Environment=` lines of
the service file:

| Variable | Default | Meaning |
|---|---|---|
| `AGENT_PORT` | `9876` | Port the device connects to |
| `AGENT_TOKEN` | empty | Optional shared secret. If set, enter the same token for this server on the device. Use letters and digits: they're quickest to type with the buttons |
| `AGENT_ALLOW_CONTROL` | `0` | `1` lets the device start, stop and restart containers. Works only when `AGENT_TOKEN` is set too |
| `AGENT_DISKS` | `/` | Host paths to show disk usage for, comma separated, e.g. `/,/mnt/data` |
| `AGENT_INTERVAL` | `3` | Seconds between samples |
| `AGENT_NAME` | host name | Name shown on the device |
| `AGENT_NET_IFACES` | all physical | Network interfaces to count, e.g. `eth0` |
| `AGENT_GPU` | `auto` | `auto` shows GPUs when one is found (see [GPUs](#gpus)); `off` never looks |

> **Docker Desktop on macOS or Windows:** the agent runs inside Docker's Linux virtual machine,
> so it reports **that VM's** CPU, memory and disk, not your computer's. A benchmark running on
> macOS won't show up. Container status is still correct. On a Linux server or cloud VM the
> numbers are the real host's.

## First start

1. The **Choose WiFi** list opens. Pick your network (2.4 GHz only), type the password with the
   on-screen keyboard, then **hold OK** (or select the `OK` key). It is saved.
2. On **Servers**, choose **+ Add** → **Server (agent)** (see below), or **Website check**.
3. Choose **Test connection**. It shows the server's name and its running/total containers.
   Then choose **Save**.

## Adding servers

The server editor has these fields:

| Field | What to enter |
|---|---|
| **IP** | The server's IP address. It starts with your network's first three numbers (e.g. `192.168.0.___`), so for a local server you usually only set the last part |
| **Host** | *Instead of an IP*: a host name such as `nas.example.com` or `raspberrypi.local` (`.local` names are looked up with mDNS on your LAN). Leave empty to use the IP |
| **Port** | `9876` unless you changed `AGENT_PORT` |
| **Name** | Optional label. Empty = the name the agent reports |
| **Token** | Only if the agent has `AGENT_TOKEN` set |

When a host name is set, it is used and the IP is ignored; the IP row shows `(using host)`.
Entering an IP clears the host name. Host names may contain `a-z`, `0-9`, `.` and `-`.
A host name is looked up on every refresh, so a server whose IP changes keeps working.

**Hold OK** on a server in the list to **edit, move up/down or delete** it (websites: open, edit, delete).

**Removing a server or website**: either **hold OK** on it in the list → **Delete**, or open
**Edit** and choose **Delete server** / **Delete website** at the bottom. Both ask
*Delete …? No / Yes* first (No is selected, so a stray OK changes nothing).

## Controls

The same idea everywhere: **UP/DOWN** move, **OK** selects, **LEFT** goes back,
**hold OK** opens extra actions.

| Screen | UP / DOWN | LEFT | RIGHT | OK | Hold OK |
|---|---|---|---|---|---|
| Servers list | select | – | open | open | server / website menu |
| Overview (all) | select | back | open | open | – |
| Server: Overview | previous / next server | back to list | History page | refresh now | edit server |
| Server: History | – | Overview | GPU page (or Containers) | refresh | refresh |
| Server: GPU (GPU servers only) | scroll (more than 2 GPUs) | History | Containers page | refresh | refresh |
| Server: Containers | select container | GPU / History | System page | container details | refresh |
| Server: System | scroll | Containers | – | refresh | refresh |
| Container details | previous / next container | back | – | actions (start/stop/restart) | refresh |
| Website | previous / next website | back | – | check now | edit website |
| Alert pop-up | – | close | open the server / website | close (or next alert) | – |
| Clock | any key goes back | | | | |
| Menus and settings | select | back | change / open | change / open | – |
| IP / port editor | change digit | previous digit (on the first digit: cancel) | next digit | save | save |
| Keyboard | move | move | move | type the key | done |
| Yes / No | toggle | toggle | toggle | choose | – |
| Games | see [Games](#games) | LEFT+RIGHT together: exit | | | pause menu |

Keyboard keys: `ABC` → capitals, `#+=` → symbols, `abc` → lowercase; `SPC` space; `DEL`
delete; `ESC` cancel; `OK` done. Held arrows repeat and speed up.

## Screens

**Servers**: the list starts with **Overview**, then your servers, then your websites.
● online · ▲ online, but something needs attention · ✕ offline / down · ◉ connecting.
On the right: CPU % and running/total containers for servers, the response time for websites.
The top bar shows how many are up and the WiFi signal.

**Overview** (first row of the list): every server and website on one screen. Servers show
`C` CPU % and `R` RAM %, with `!2` when 2 containers need attention; websites show the response
time or `down`. The last row opens **Recent alerts**.

**Server overview**: bars for CPU, RAM and the first disk; load average; temperature (if the server
has a sensor); uptime; containers running, with `!3` meaning 3 need attention; `GPU 87%` (the
busiest GPU) if the server has one. The dots in the top bar show which page you're on (four, or
five with the GPU page).

**History**: graphs of CPU, RAM, GPU (busiest GPU, only on GPU servers) and network (receive + transmit) for the last ~30 minutes, one
sample every 18 s, newest on the right. The dotted line is the top of the scale (100 %, or the
busiest network moment, shown on the left). Gaps mean the server was offline. History is kept
in memory, so it starts again after a restart.

**GPU** (only when the server has a GPU): two GPUs per screen, **UP/DOWN** scroll if there are
more (up to 4). For each: name, temperature, power draw, a usage bar and a VRAM bar.

**Containers**: problems first, then running, then stopped.
A container **needs attention** when it is crash-looping (restarting), dead, unhealthy, or
crashed in the last 24 hours. Containers that exited long ago, or were stopped on purpose
(exit code 0, 130 or 143), are shown as *stopped*, not as problems. On the right: CPU % for
running containers, otherwise `exit 1`, `stopped`, `paused`, `restart`...

| Icon | Meaning |
|---|---|
| ● | running |
| ◉ | running, health check starting |
| ▲ | unhealthy or restarting |
| ✕ | crashed recently, or dead |
| ○ | stopped / created |
| ‖ | paused |

**Container details**: state and health, Docker's status text (e.g. `Up 2 hours (healthy)`),
CPU, memory and memory limit, image, compose project. A `NEEDS ATTENTION` bar marks problems.
**OK** opens Start / Stop / Restart if the agent allows it (see [Container control](#container-control)).

**System**: network receive/transmit per second, CPU and cores, load, memory, swap, every
disk, temperature, each GPU, uptime, OS, kernel, Docker version, address, agent version, and how long
ago it was updated.

**Offline**: `OFFLINE` with the reason (`Can't connect`, `Timed out`, `Host not found`,
`Wrong token (401)`...) and the address. The last data is kept and marked `OFFLINE` once a
server that was working stops answering.

Long names scroll on the selected row.

## Settings

Servers list → **Settings**:

| Item | Options |
|---|---|
| WiFi | Scan and join a network (also hidden networks) |
| Refresh | 2 / **3** / 5 / 10 / 30 s: how often the server on screen updates |
| Brightness | Low / Medium / **High** / Max |
| Screen off | **Never** / 30 s / 1 / 5 / 15 / 30 min. Any button (or a new alert) wakes it. Use it if the tracker runs all day, to avoid OLED burn-in |
| Clock after | Off / 1 / **5** / 15 min without a key press: show the [clock](#clock) |
| Time zone | UTC−12 … UTC+14 (default **UTC+6**). No daylight saving: change it by hand when your clocks change |
| Time format | **24h** / 12h |
| Alerts > | What to alert on, beep, test, recent alerts (see [Alerts](#alerts)) |
| Phone alerts > | Notifications through ntfy, **off** by default (see [Phone alerts](#phone-alerts-optional)) |
| WiFi update > | Firmware updates over WiFi, **off** by default (see [Wireless update](#wireless-update)) |
| WiFi power | **8.5** / 11 / 15 / 19.5 dBm. How strongly the board transmits. Many Super Mini boards only connect at low power; raise it if the range is poor |
| About | Credits, firmware version, IP, signal, MAC, free memory, uptime |
| Factory reset | Erases WiFi, servers and settings |

## Alerts

The device watches every server and website in the background, also while you're on another
screen or playing a game. When a problem **starts**, it:

1. turns the screen on (if it was off) and shows a flashing **ALERT** pop-up with the server
   name and what's wrong (a game underneath pauses),
2. beeps three times if a buzzer is fitted (and again every minute, up to 3 times, until you
   press a key),
3. sends a phone notification, if [Phone alerts](#phone-alerts-optional) are on.

On the pop-up: **OK** closes it (or shows the next one), **RIGHT** opens that server or website.
Each problem alerts **once**; when it's fixed, a "back to normal" entry is added to **Recent
alerts** (and sent to your phone if *When fixed* is on).

Settings → **Alerts**:

| Item | Default | Alerts when |
|---|---|---|
| Alerts | On | Master switch |
| Server down | On | A server stops answering (2 failed checks in a row) |
| CPU above | 90% | CPU stays above the limit for 3 checks in a row (short spikes are ignored) |
| RAM above | 90% | RAM is above the limit for 2 checks in a row |
| Disk above | 90% | The fullest disk is above the limit |
| GPU above | 85C | The hottest GPU is above the limit (80 / 85 / 90 °C or Off) for 2 checks in a row |
| Containers | On | A container needs attention (crash loop, unhealthy, crashed). Alerts again if more break |
| Website down | On | A website check fails twice in a row |
| Beep | On | Use the buzzer on GPIO10 (nothing happens without one) |
| Test alert | | Shows a test pop-up and beeps (not sent to the phone) |
| Recent alerts | | The last 12 alerts and recoveries, newest first |

A condition clears a little below the limit (CPU 5 %, RAM 3 %, disk 2 %), so a value hovering
around the limit doesn't alert again and again (GPU: 5 °C).

## Website checks

Watch any URL without installing anything: **+ Add** → **Website check**, enter the URL
(`https://` is filled in; plain `http://` and ports such as `http://192.168.1.5:8123` work too)
and an optional name, then **Test** and **Save**. Up to 6 websites.

- The device sends a `GET` request every 60 s (every 15 s while the website is on screen).
  Any answer **below 400** counts as up (200 OK, redirects...); 4xx/5xx or no answer is down.
- The website screen shows UP/DOWN, the HTTP status, the response time, how long it has been
  up or down, and a graph of response times for the last ~30 minutes.
- HTTPS is encrypted, but the device has no certificate store, so it checks that the site
  answers, not who it is.

## GPUs

If a server has a graphics card, the agent (1.2+) reports it and the device adds a **GPU** page,
a GPU graph on the History page, `GPU xx%` on the server overview and a GPU temperature alert.
Servers without one look exactly as before.

**NVIDIA**: the agent runs `nvidia-smi`, which comes with the NVIDIA driver.
- Without Docker (systemd): nothing to do.
- With Docker: install the [NVIDIA Container Toolkit](https://docs.nvidia.com/datacenter/cloud-native/container-toolkit/latest/install-guide.html)
  on the server, then start the agent with the GPU file added:
  ```sh
  docker compose -f docker-compose.yml -f docker-compose.gpu.yml up -d --build
  docker exec server-tracker-agent nvidia-smi -L     # should list your GPUs
  ```
  It only asks for the `utility` capability (monitoring), not CUDA.

**AMD** (`amdgpu` driver on Linux): read from `/sys/class/drm`. Nothing extra is needed.

Shown per GPU: usage %, VRAM used/total, temperature and power draw (a value the card doesn't
report is left out). Up to 4 GPUs per server. Intel GPUs and Apple Silicon aren't supported.

## Container control

The device can **start, stop and restart** containers. This is **off** on the agent unless you
allow it, and it always needs a token:

1. In `agent/docker-compose.yml` set `AGENT_TOKEN` (e.g. `k7m2x9q4`) and
   `AGENT_ALLOW_CONTROL: "1"`, then `docker compose up -d --build`.
2. On the device, set the same **Token** for that server (Hold OK → Edit).
3. Open a container → **OK** → **Restart** / **Stop** (running) or **Start** (stopped) →
   confirm with **Yes**.

Without both settings the agent answers `403` and the device shows *Control off on agent*.
Every action is written to the agent's log (`docker logs server-tracker-agent`).

## Clock

After a few minutes without a key press (Settings → *Clock after*), a big clock appears with the
date and a summary line: **All 5 OK**, or **2 need attention**. Any key goes back to where you
were. It moves a few pixels every minute against burn-in. The time comes from the internet (NTP)
once WiFi is connected; without internet the clock isn't shown. If *Screen off* is shorter
than *Clock after*, the screen just turns off.

## Phone alerts (optional)

Off by default: the device works fully without it. When on, alerts are also sent through
[ntfy](https://ntfy.sh), a free push service with an Android/iOS app and no account needed.

1. Install the **ntfy** app and subscribe to a topic name that's hard to guess, e.g.
   `servers-7k2q` (anyone who knows the name can read it on the public server).
2. On the device: Settings → **Phone alerts** → **Topic** = the same name. Turning *Phone alerts*
   on asks for the topic if it isn't set yet.
3. **Send test**. The phone should show "Server Tracker".

*Server* is `ntfy.sh` by default; for your own ntfy server enter e.g. `http://192.168.1.5:8080`.
*When fixed* also sends "back to normal" messages. Messages that can't be sent are retried three
times (after 10 s, 30 s, 90 s) and then dropped. Messages contain only the server or website name
and the problem, e.g. `ALERT: nas-01` / `RAM 93% (limit 90%)`.

## Wireless update

Send new firmware over WiFi instead of USB (from a computer on the same network):

1. On the device: Settings → **WiFi update** → turn it on and set a **password** (8+ characters).
   The screen shows the device's name (`server-tracker.local`) and IP.
2. On the computer:
   ```sh
   pio run -e ota -t upload --upload-port 192.168.1.57    # or server-tracker.local
   ```
   and enter the password when asked (or `export PLATFORMIO_UPLOAD_FLAGS="--auth=yourpassword"`).
3. The device shows a progress bar and restarts with the new firmware. Settings are kept.

The device only listens for updates while this is on and a password is set. Turn it off when
you're done. If an update fails halfway, the old firmware keeps running.

## Games

Servers list → **Games** opens the arcade. Each game keeps its best score (shown in the
list, saved on the device).

Getting out of a game, the same in all of them:

| Keys | What happens |
|---|---|
| **LEFT + RIGHT together** | Exit straight back to the Arcade, at any moment (a new best score is still saved) |
| **Hold OK** | Pause menu: Resume / Restart / Exit (in Minesweeper it places a flag instead) |
| **LEFT** (after *game over*) | Exit; **OK** plays again. Keys are ignored for the first 0.7 s of the game-over box, so a late game keypress doesn't skip it |

A reminder (`L+R: exit  hold OK: pause`) is shown for a moment when a game starts (any key
hides it). If an alert pops up during a game, the game is paused when you come back.

| Game | Goal | Keys |
|---|---|---|
| **Snake** | Eat the blinking food to grow; don't hit the wall or yourself. It speeds up as you grow. 1 point per food | Arrows turn |
| **Bricks** | Keep the ball in play with the paddle and clear the wall. Where the ball hits the paddle sets its angle. 3 lives; every cleared wall starts a faster level. 10 points per brick, 50 per level | LEFT/RIGHT (hold) move, OK or UP launch |
| **Paddle Duel** | First to 7 against the CPU. The CPU gets quicker with every point you score. Score = your points | UP/DOWN (hold) move |
| **Meteor Storm** | Shoot falling rocks before they hit your ship. Big rocks take two hits; small ones are worth more. More rocks over time; 3 lives | LEFT/RIGHT (hold) move, UP (hold) or OK fire |
| **Runner** | Run as far as you can: jump over crates, duck under the flying drones (they appear after a while). It keeps speeding up. Score = distance | UP or OK jump, DOWN (hold) duck / drop faster |
| **Stack Tower** | Drop the sliding block onto the tower. Whatever hangs over the edge is cut off, so the blocks get narrower; miss completely and it's over. A perfect drop keeps the full width and scores +2 | OK, UP or DOWN drop |
| **Block Drop** | Falling-blocks puzzle: fill a whole row to clear it. Clearing several rows at once scores more (100 / 300 / 500 / 800, times the level); every 10 rows the level goes up and blocks fall faster. The dots show where the block will land | LEFT/RIGHT move, UP turn, DOWN (hold) faster, OK drop |
| **Slide Puzzle** | Put the tiles back in order 1-15 by sliding them into the gap. Tiles already in place are filled. Score = 1000 − 3 per move − 1 per second (min. 10). The clock starts with your first move | Arrows slide the tile next to the gap |
| **Sudoku** | A new puzzle every game, always with exactly one solution. Fill every row, column and 3x3 box with 1-9. Your numbers are underlined; cells holding the same number as the cursor are marked in the corners. A wrong number isn't placed: it flashes and counts as a mistake, and 3 mistakes end the game. Score = 3000 − 2 per second − 300 per mistake (at least 100) | Arrows move. OK on an empty cell → UP/DOWN pick 1-9 (or *clr*), OK sets it, LEFT goes back |
| **Minesweeper** | Open every cell that isn't a mine on an 18 × 8 field with 22 mines. A number tells how many mines touch that cell. Your first cell is never a mine. Score = 1000 − 3 per second (at least 100) | Arrows move. OK opens; on a number whose mines are all flagged, OK opens its neighbours. **Hold OK** puts or removes a flag (so this game has no pause menu, but an alert still pauses it) |
| **Pool** | 8-ball against the CPU. ● solids, ⊖ stripes, 8-ball filled with a hole, ○ cue ball. The first ball you pot (after the break) decides your group; pot all of yours, then the 8. Your turn continues while you pot your own balls. **Fouls** (cue ball potted, hitting nothing, or hitting the wrong ball first) give the other player *ball in hand*: move the cue ball anywhere. Potting the 8 early, or with a foul, loses. The dotted guide shows where the cue ball hits and where the target ball goes. Win = 100 + 10 per CPU ball left | LEFT/RIGHT aim (UP/DOWN fine), OK → power bar, OK again shoots (LEFT cancels). Ball in hand: arrows move, OK places |

Server polling keeps running while you play, and the screen never turns off during a game.

## Monitoring cloud servers

The same agent works on a cloud VM (AWS, Google Cloud, DigitalOcean, Hetzner, Oracle...).
Because the connection goes over the internet, add a token and a firewall rule:

1. On the VM, set `AGENT_TOKEN` in `docker-compose.yml` (e.g. `k7m2x9q4`) and run
   `docker compose up -d --build`.
2. Find your home's public IP: `curl ifconfig.me` (from home).
3. In the provider's firewall, allow **TCP 9876 only from that IP** (`YOUR_HOME_IP/32`):

   | Provider | Where |
   |---|---|
   | AWS | EC2 → Security Group → Inbound rules |
   | Google Cloud | VPC network → Firewall |
   | DigitalOcean / Hetzner | Cloud Firewall |
   | Oracle Cloud | Security List **and** the VM's iptables |

   If the VM runs ufw as well: `sudo ufw allow from YOUR_HOME_IP to any port 9876 proto tcp`.
4. Check it from home:
   `curl -H "Authorization: Bearer k7m2x9q4" http://SERVER:9876/api/v1/summary`
5. On the device: **+ Add** → **Server (agent)** → **Host** = the server's DNS name (or **IP** = its public
   IP), **Port** 9876, **Token** `k7m2x9q4` → **Test connection** → **Save**.

Tips: use a **host name** or a **static/elastic IP**, because cloud IPs can change when a VM restarts.
If your home IP changes, update the firewall rule.

## Security

- The agent is **read-only** by default, but it can read the Docker socket and shows container
  names, images and system details. [Container control](#container-control) is off unless you
  set both `AGENT_ALLOW_CONTROL=1` and `AGENT_TOKEN`.
- The device talks **plain HTTP** (no TLS): the token and data are not encrypted.
- So keep port 9876 to your **LAN** or VPN, or, for cloud servers, allow it **only from your
  home IP** and set a token. Never open it to the whole internet.
- On a LAN with ufw: `sudo ufw allow from 192.168.1.0/24 to any port 9876`.
- The token, the ntfy topic and the update password are stored on the device in flash (NVS).
- Wireless update and phone alerts are off by default. The update password protects uploads;
  turn wireless update off when you don't need it.

## Troubleshooting

| Problem | Fix |
|---|---|
| WiFi never connects | Use a **2.4 GHz** network. Keep *WiFi power* at 8.5 dBm (many Super Minis fail at full power). Check the password; capitals are on the `ABC` page |
| WiFi drops / weak signal | Try *WiFi power* 11 or 15 dBm; move the board away from metal |
| `Can't connect` | The agent isn't running, the IP/port is wrong, or a firewall blocks it. Test from a computer: `curl http://SERVER:9876/health` |
| `Timed out` | Firewall dropping packets (typical for cloud VMs without a rule) |
| `Host not found` | Typo in the host name, or no DNS on your network for it. For `.local` names the server must run mDNS (avahi) and be on the same LAN |
| `Wrong token (401)` | The token on the device doesn't match `AGENT_TOKEN` |
| `Agent starting` | The agent has just started; wait a few seconds |
| No GPU page on a GPU server | Update the agent to 1.2+. NVIDIA in Docker: start it with `docker-compose.gpu.yml` and check `docker exec server-tracker-agent nvidia-smi -L` (needs the NVIDIA Container Toolkit). `curl …/api/v1/summary` should show a non-empty `gpus` |
| `Docker unavailable` | The agent can't read `/var/run/docker.sock` (check the volume, or the `docker` group for systemd) |
| CPU looks too low on a Mac/Windows PC | Docker Desktop: the agent sees its Linux VM, not your computer (see [Agent settings](#agent-settings)) |
| Disk shows a small size | `/` may be small with data elsewhere. Set `AGENT_DISKS=/,/var/lib/docker` or your data mount |
| A button does nothing | Use diagonal legs; check the button goes to the right GPIO and GND |
| Display stays black | Check VCC on **3V3**, SDA↔GPIO8, SCL↔GPIO9; the module must be I2C (4 pins) |
| Want to show a screen | Open the serial monitor at 115200 and send `s`: the screen is printed as a PBM image |
| No alert pop-ups | Settings → Alerts → *Alerts* On, and the matching item on. *Test alert* shows what one looks like |
| No beep | Buzzer **+** on GPIO10, **−** on GND; Settings → Alerts → *Beep* On; try *Test alert* |
| `Control off on agent` | Set `AGENT_ALLOW_CONTROL: "1"` **and** `AGENT_TOKEN` on the agent, rebuild it, and set the token on the device |
| `Not found (old agent?)` on a container action | Update the agent (`docker compose up -d --build`); control needs agent 1.1 |
| Clock never shows | It needs internet time (NTP); check *Clock after* isn't Off and *Screen off* isn't shorter |
| Phone alert test fails | Check the topic and server; `Can't reach server` means no internet or a wrong server address |
| Wireless upload fails | WiFi update on, same network, right password; use the IP if `server-tracker.local` isn't found. The first 1.3 upload must be over USB |
| Website shows `HTTP 403` / `HTTP 405` | Some sites block simple clients or `GET` checks; try a different page of the site |

## Agent API

`GET /api/v1/summary?max=40`, with header `Authorization: Bearer <token>` if a token is set:

```json
{"v":1,"agent":"1.2.0","name":"nas-01","os":"Ubuntu 24.04.1 LTS","kernel":"6.8.0-49-generic",
 "up":3456789,"cpu":12.5,"cores":8,"load":[0.52,0.40,0.31],
 "mem":[2895,32010],"swap":[0,4095],"disks":[{"m":"/","u":201000,"t":467000}],
 "net":[131072,24576],"temp":48.5,"ctl":false,"age":0.8,
 "gpus":[{"n":"RTX 3090","u":87.0,"mu":18234,"mt":24576,"t":71.0,"p":312.4}],
 "docker":{"ok":true,"err":"","ver":"27.3.1","run":9,"total":12,"bad":1,
  "c":[{"n":"jellyfin","i":"jellyfin/jellyfin:10.10","s":"running","st":"Up 6 days (healthy)",
        "h":"healthy","x":null,"p":"media","cpu":12.5,"mem":845.2,"lim":0,"b":false}]}}
```

| Field | Meaning |
|---|---|
| `mem`, `swap`, disk `u`/`t` | used / total in MiB |
| `net` | receive / transmit, bytes per second |
| `temp` | °C, or `null` |
| `age` | seconds since the sample was taken |
| `ctl` | container control allowed (agent 1.1+) |
| `gpus` | agent 1.2+, empty when there is none: `n` name, `u` usage %, `mu`/`mt` VRAM used/total MiB, `t` °C, `p` watts (`u`, `t`, `p` may be `null`) |
| `docker.run` / `total` / `bad` | running / all / needing attention |
| container `s`, `st`, `h`, `x` | state, Docker status text, health, exit code |
| container `cpu` | % (100 = one core, Docker's convention), `null` when not running |
| container `mem`, `lim` | MiB used, memory limit (0 = none) |
| container `b` | needs attention |
| `?max=N` | list at most N containers (problems are listed first) |

`GET /health` returns `{"ok":true}` and needs no token.

`POST /api/v1/containers/<name>/<start|stop|restart>` (token required, and only when
`AGENT_ALLOW_CONTROL=1`): `200 {"ok":true,"changed":true}`; `changed` is false when it was
already in that state. `403` control off, `401` wrong token, `404` unknown container.

## How it works

- **Agent**: a background thread samples every `AGENT_INTERVAL` seconds. CPU and network
  rates come from the difference between two samples of `/proc`. Container CPU and memory come
  from Docker's stats API, fetched in parallel. Requests are answered from the latest sample,
  so they're fast.
- **Device**: a background task polls the servers. The server **on screen** is polled at the
  *Refresh* rate; the others every 10 s or more, so the list stays current. One failed poll
  doesn't flip a server to offline; two in a row do. Host names are resolved on each poll
  (DNS, or mDNS for `.local`).
- The device stores up to **40 containers per server** (problems first); the counts still
  cover all of them.
- WiFi reconnects automatically. If the network disappears, it retries every 15 s.
- **Websites** are checked by the same background task, between server polls. **Alerts** are
  evaluated after every check; phone messages wait in a small queue and are sent by that task
  too, so a slow network never freezes the screen.
- **History** keeps 100 samples per server and website in RAM (about 30 minutes).

## Project layout

```
platformio.ini        board, libraries, partitions, wireless update target
src/
  main.cpp            setup / loop, serial screenshot command
  config.h            pins, limits, timeouts
  model.h             data structures
  app.*               saved servers, websites, settings and WiFi (NVS), shared state
  net.*               WiFi, name lookup, background poller (agents + websites), time
  alerts.*            alert rules, recent alerts, buzzer
  notify.*            phone alerts (ntfy) with retries
  ota.*               wireless firmware update
  parse.*             agent JSON → ServerData
  buttons.*           debounce, auto-repeat, long press
  gfx.*               display helpers, icons, number formatting
  ui.*                screen stack, sleep, toasts
  screens_common.cpp  message box, yes/no, keyboard
  screens_servers.cpp server list, dashboard + history, containers + actions, server editor
  screens_settings.cpp settings, WiFi setup, about
  screens_monitor.cpp overview, alert pop-up, recent alerts, websites, clock,
                      alert / phone / wireless update settings
  games.cpp           arcade: Snake, Bricks, Paddle Duel, Meteor Storm, Runner, Stack Tower,
                      Block Drop, Slide Puzzle, Sudoku, Minesweeper, Pool
agent/
  server_tracker_agent.py       the agent
  test-load/docker-compose.yml  test containers: CPU/RAM load and every container state
  Dockerfile, docker-compose.yml
  docker-compose.gpu.yml        add-on for NVIDIA GPUs
  server-tracker-agent.service  systemd alternative
docs/
  circuit.svg, make_circuit.py  circuit diagram and its generator
  demo.gif                      the animation at the top
  photos/                       pictures of the finished device
tools/demo/                     PC simulator that renders demo.gif from the firmware code
```

## Demo GIF

[docs/demo.gif](docs/demo.gif) is rendered, not filmed. [tools/demo/demo.cpp](tools/demo/demo.cpp)
compiles the real screen code from `src/` for a PC (with small stand-ins for the Arduino, WiFi and
display libraries in `tools/demo/stubs/`). It loads sample servers, presses buttons on a script,
and records every frame the firmware sends to the display. [make_gif.py](tools/demo/make_gif.py)
turns the frames into an OLED-style GIF. To make a new one after changing the screens:

```sh
pio run                      # once, downloads U8g2 and ArduinoJson into .pio/libdeps
sh tools/demo/build.sh       # needs Docker (compiles in a gcc container) and Python with Pillow
```

## Credits

Created by **Muntakim Ali Rashfi**

- LinkedIn: [muntakimbd](https://www.linkedin.com/in/muntakimbd)
- GitHub: [muntakim181](https://github.com/muntakim181)

The same credits are on the device under Settings → About.
