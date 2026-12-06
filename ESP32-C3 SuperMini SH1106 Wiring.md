# Wiring Diagram: ESP32-C3 Super Mini + SH1106 1.3" OLED + 5 Push Buttons

## Components

| # | Component | Model / Details |
|---|---|---|
| 1 | Microcontroller | **ESP32-C3 Super Mini** (ESP32-C3FN4, RISC-V, native USB-C) |
| 2 | Display | **SH1106 1.3" OLED, 128x64, I2C (4-pin: SCL, SDA, VCC, GND)**, address `0x3C` |
| 3 | Buttons | **5 x 4-pin tactile push buttons** (6x6 mm or 12x12 mm) |
| 4 | Misc | Breadboard, jumper wires (no resistors needed, internal pull-ups used) |

---

## Wiring Diagram

```
        SH1106 1.3" OLED 128x64 (I2C)
        ┌─────────────────────────────┐
        │   ┌─────────────────────┐   │
        │   │                     │   │
        │   │       SCREEN        │   │
        │   │                     │   │
        │   └─────────────────────┘   │
        │   SCL   SDA   VCC   GND     │
        └────┬─────┬─────┬─────┬──────┘
             │     │     │     │
           SCL   SDA   VCC   GND
        (yellow)(green)(red)(black)
             │     │     │     │
             │     │     │     └──────────────────┐
             │     │     └─────────────────────┐  │
             │     └────────────────────────┐  │  │
             └───────────────────────────┐  │  │  │
                                         │  │  │  │
                     ┌───────────────────┼──┼──┼──┼──┐
                     │                   │  │  │  │  │
                     │   GPIO9 (SCL) ◄───┘  │  │  │  │
                     │   GPIO8 (SDA) ◄──────┘  │  │  │
                     │   3V3   (VCC) ◄─────────┘  │  │
                     │   GND   (GND) ◄────────────┘  │
                     │                               │
                     │      ESP32-C3 SUPER MINI      │
                     │           [ USB-C ]           │
                     │                               │
                     │                         GPIO3 ├───[ BTN1 UP    ]───┐
                     │                         GPIO4 ├───[ BTN2 DOWN  ]───┤
                     │                         GPIO5 ├───[ BTN3 LEFT  ]───┤
                     │                         GPIO6 ├───[ BTN4 RIGHT ]───┤
                     │                         GPIO7 ├───[ BTN5 OK    ]───┤
                     │                               │                    │
                     │                           GND ├────────────────────┘
                     │                               │      (shared GND)
                     └───────────────────────────────┘
```

```mermaid
flowchart LR
    subgraph MCU["ESP32-C3 Super Mini"]
        V33["3V3"]
        G["GND"]
        P8["GPIO8 (SDA)"]
        P9["GPIO9 (SCL)"]
        P3["GPIO3"]
        P4["GPIO4"]
        P5["GPIO5"]
        P6["GPIO6"]
        P7["GPIO7"]
    end

    subgraph OLED["SH1106 1.3in OLED 128x64 (I2C) - pins: SCL, SDA, VCC, GND"]
        OSCL["1. SCL"]
        OSDA["2. SDA"]
        OV["3. VCC"]
        OG["4. GND"]
    end

    P9 --- OSCL
    P8 --- OSDA
    V33 --- OV
    G --- OG

    P3 --- B1["BTN1 UP"] --- GND2["GND"]
    P4 --- B2["BTN2 DOWN"] --- GND2
    P5 --- B3["BTN3 LEFT"] --- GND2
    P6 --- B4["BTN4 RIGHT"] --- GND2
    P7 --- B5["BTN5 OK"] --- GND2
```

---

## Connection Tables

### SH1106 OLED → ESP32-C3 Super Mini

OLED header order (left to right, as printed on the module): **SCL, SDA, VCC, GND**

| OLED Pin # | OLED Pin | ESP32-C3 Super Mini Pin | Wire color (suggested) |
|---|---|---|---|
| 1 | SCL | GPIO9 | Yellow |
| 2 | SDA | GPIO8 | Green |
| 3 | VCC | 3V3 | Red |
| 4 | GND | GND | Black |

### Push Buttons → ESP32-C3 Super Mini

| Button | Function | Leg A | Leg B (diagonal) |
|---|---|---|---|
| BTN1 | UP | GPIO3 | GND |
| BTN2 | DOWN | GPIO4 | GND |
| BTN3 | LEFT | GPIO5 | GND |
| BTN4 | RIGHT | GPIO6 | GND |
| BTN5 | OK / SELECT | GPIO7 | GND |

---

## 4-Pin Button: Which Legs to Use

```
     Leg 1 ●───────● Leg 2      Leg 1 & Leg 2 = always connected
           │       │
           │  [ ]  │            Leg 3 & Leg 4 = always connected
           │       │
     Leg 3 ●───────● Leg 4      Pressing joins the two pairs

   Use DIAGONAL legs (1 & 4, or 2 & 3): one to GPIO, the other to GND.
```

---

## Notes

- Power the OLED from **3V3**, not 5V.
- Buttons use `INPUT_PULLUP`: **HIGH = released, LOW = pressed**.
- **Do not** put buttons on GPIO2, GPIO8 or GPIO9 (strapping pins; pressing at power-up can stop boot).
- Spare GPIOs for later: GPIO0, GPIO1, GPIO10, GPIO20, GPIO21.
- Arduino IDE: board **"ESP32C3 Dev Module"**, **USB CDC On Boot: Enabled**.
- Library: **U8g2** → `U8G2_SH1106_128X64_NONAME_F_HW_I2C`, with `Wire.begin(8, 9);`
