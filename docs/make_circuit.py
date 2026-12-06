import sys
out = sys.argv[1]
W, H = 1000, 640
e = []
def add(s): e.append(s)
def text(x, y, s, size=13, anchor="start", fill="#222", weight="normal", family="Helvetica, Arial, sans-serif"):
    add(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" fill="{fill}" font-weight="{weight}" font-family="{family}">{s}</text>')
def line(x1, y1, x2, y2, color="#222", w=2.5):
    add(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" stroke-width="{w}" stroke-linecap="round"/>')
def dot(x, y, color="#222"):
    add(f'<circle cx="{x}" cy="{y}" r="3.5" fill="{color}"/>')
def ground(x, y):
    line(x, y, x, y + 10, "#222")
    for i, half in enumerate((11, 7, 3)):
        line(x - half, y + 10 + i * 4, x + half, y + 10 + i * 4, "#222", 2)
def v33(x, y, color="#c62828"):
    line(x, y, x, y - 12, color)
    add(f'<polygon points="{x-9},{y-12} {x+9},{y-12} {x},{y-21}" fill="{color}"/>')
    text(x, y - 25, "3V3", 12, "middle", color, "bold")
def button(xa, xb, y, label, color):
    # wire, contacts, actuator
    line(xa, y, xa + 16, y, color); line(xb - 16, y, xb, y, "#222")
    add(f'<circle cx="{xa+20}" cy="{y}" r="4" fill="white" stroke="#222" stroke-width="2"/>')
    add(f'<circle cx="{xb-20}" cy="{y}" r="4" fill="white" stroke="#222" stroke-width="2"/>')
    line(xa + 14, y - 10, xb - 14, y - 10, "#222", 2.5)
    m = (xa + xb) / 2
    line(m, y - 10, m, y - 18, "#222", 2.5); line(m - 7, y - 18, m + 7, y - 18, "#222", 2.5)
    text(m, y - 24, label, 12, "middle", "#222", "bold")

add(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">')
add(f'<rect width="{W}" height="{H}" fill="white"/>')
text(W / 2, 34, "Server Tracker: ESP32-C3 Super Mini + SH1106 1.3&quot; OLED + 5 buttons (+ optional buzzer)", 20, "middle", "#111", "bold")

# --- board ---
bx, by, bw, bh = 400, 110, 200, 420
add(f'<rect x="{bx+70}" y="{by-16}" width="60" height="26" rx="7" fill="#9e9e9e" stroke="#555" stroke-width="2"/>')
text(bx + 100, by - 22, "USB-C", 11, "middle", "#555")
add(f'<rect x="{bx}" y="{by}" width="{bw}" height="{bh}" rx="14" fill="#1d3557" stroke="#0b1d33" stroke-width="3"/>')
add(f'<rect x="{bx+60}" y="{by+190}" width="80" height="70" rx="4" fill="#2b2b2b"/>')
text(bx + 100, by + 222, "ESP32-C3", 12, "middle", "#eee", "bold")
text(bx + 100, by + 240, "Super Mini", 11, "middle", "#ccc")
left = ["5V", "GND", "3V3", "GPIO4", "GPIO3", "GPIO2", "GPIO1", "GPIO0"]
right = ["GPIO5", "GPIO6", "GPIO7", "GPIO8", "GPIO9", "GPIO10", "GPIO20", "GPIO21"]
used = {"GND", "3V3", "GPIO4", "GPIO3", "GPIO5", "GPIO6", "GPIO7", "GPIO8", "GPIO9", "GPIO10"}
ys = [150 + i * 48 for i in range(8)]
for name, y in zip(left, ys):
    c = "#ffd54f" if name in used else "#7a8899"
    add(f'<circle cx="{bx+16}" cy="{y}" r="6" fill="{c}" stroke="#0b1d33" stroke-width="1.5"/>')
    text(bx + 28, y + 4, name, 12, "start", "#fff" if name in used else "#9fb0c3", "bold" if name in used else "normal")
for name, y in zip(right, ys):
    c = "#ffd54f" if name in used else "#7a8899"
    add(f'<circle cx="{bx+bw-16}" cy="{y}" r="6" fill="{c}" stroke="#0b1d33" stroke-width="1.5"/>')
    text(bx + bw - 28, y + 4, name, 12, "end", "#fff" if name in used else "#9fb0c3", "bold" if name in used else "normal")
Y = dict(zip(left, ys)); Y.update(zip(right, ys))

# --- power from the board ---
line(bx + 10, Y["GND"], 350, Y["GND"]); dot(bx + 16, Y["GND"]); ground(350, Y["GND"])
line(bx + 10, Y["3V3"], 330, Y["3V3"], "#c62828"); dot(bx + 16, Y["3V3"], "#c62828"); v33(330, Y["3V3"])

# --- buttons on the left: UP GPIO3, DOWN GPIO4 ---
for gpio, label, color in (("GPIO4", "DOWN", "#1565c0"), ("GPIO3", "UP", "#1565c0")):
    y = Y[gpio]
    line(bx + 10, y, 300, y, color); dot(bx + 16, y, color)
    button(220, 300, y, label, color)
    line(220, y, 190, y, "#222"); ground(190, y)

# --- buttons on the right: LEFT GPIO5, RIGHT GPIO6, OK GPIO7 ---
for gpio, label in (("GPIO5", "LEFT"), ("GPIO6", "RIGHT"), ("GPIO7", "OK")):
    y = Y[gpio]
    line(bx + bw - 10, y, 690, y, "#1565c0"); dot(bx + bw - 16, y, "#1565c0")
    button(690, 770, y, label, "#1565c0")
    line(770, y, 800, y, "#222"); ground(800, y)

# --- optional buzzer on GPIO10 (alerts) ---
y = Y["GPIO10"]
line(bx + bw - 10, y, 668, y, "#6a1b9a"); dot(bx + bw - 16, y, "#6a1b9a")
add(f'<circle cx="690" cy="{y}" r="20" fill="#222" stroke="#111" stroke-width="2"/>')
add(f'<circle cx="690" cy="{y}" r="5" fill="#555"/>')
text(680, y - 8, "+", 13, "middle", "#fff", "bold")
line(712, y, 740, y, "#222"); ground(740, y)
text(690, y + 36, "BUZZER (optional)", 11, "middle", "#6a1b9a", "bold")
text(690, y + 50, "+ to GPIO10, - to GND", 10, "middle", "#555")

# --- OLED ---
ox, oy, ow, oh = 850, 270, 130, 210
add(f'<rect x="{ox}" y="{oy}" width="{ow}" height="{oh}" rx="8" fill="#0d47a1" stroke="#082a63" stroke-width="3"/>')
add(f'<rect x="{ox+48}" y="{oy+30}" width="{ow-58}" height="{oh-80}" rx="3" fill="#050505"/>')
text(ox + 84, oy + 85, "SH1106", 12, "middle", "#7fd3ff", "bold", "Menlo, monospace")
text(ox + 84, oy + 103, "128x64", 11, "middle", "#7fd3ff", "normal", "Menlo, monospace")
text(ox + 84, oy + 121, "0x3C", 11, "middle", "#7fd3ff", "normal", "Menlo, monospace")
text(ox + ow / 2, oy + oh + 20, "1.3&quot; OLED", 12, "middle", "#222", "bold")
pins = [("SDA", Y["GPIO8"], "#2e7d32"), ("SCL", Y["GPIO9"], "#d4a017"), ("VCC", Y["GPIO10"], "#c62828"), ("GND", Y["GPIO20"], "#222")]
for name, y, color in pins:
    add(f'<circle cx="{ox+10}" cy="{y}" r="5" fill="#ffd54f" stroke="#082a63" stroke-width="1.5"/>')
    text(ox + 20, y + 4, name, 11, "start", "#fff", "bold")
for name, gpio, color in (("SDA", "GPIO8", "#2e7d32"), ("SCL", "GPIO9", "#d4a017")):
    y = Y[gpio]
    line(bx + bw - 10, y, ox + 5, y, color, 3); dot(bx + bw - 16, y, color)
    text(720, y - 8, f"{name} ({'green' if name == 'SDA' else 'yellow'})", 11, "middle", color, "bold")
line(ox + 5, Y["GPIO10"], 815, Y["GPIO10"], "#c62828"); v33(815, Y["GPIO10"])
line(ox + 5, Y["GPIO20"], 815, Y["GPIO20"], "#222"); ground(815, Y["GPIO20"])

# --- legend ---
ly = 572
add(f'<rect x="30" y="{ly-22}" width="940" height="76" rx="8" fill="#f5f7fa" stroke="#d0d7de"/>')
ground(52, ly - 12); text(72, ly + 2, "= GND (all grounds are connected together)", 12)
v33(390, ly + 4); text(406, ly + 2, "= 3V3 pin of the board (power the OLED from 3V3, not 5V)", 12)
text(46, ly + 26, "Buttons: one leg to the GPIO, the diagonal leg to GND. Internal pull-ups are used, so no resistors (pressed = LOW).", 12)
text(46, ly + 44, "Avoid buttons on GPIO2/8/9 (boot pins). Pin positions follow the common Super Mini layout; check the labels on your board.", 12, "start", "#555")
add('</svg>')
open(out, "w").write("\n".join(e))
print("wrote", out)
