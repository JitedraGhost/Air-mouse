# JT AIR MOUSE: BLE Air Mouse with ESP32-C3 + MPU6050

A wireless **Bluetooth Low Energy air mouse** that you move through the air like a pointer. An MPU6050 gyroscope drives the cursor, two push buttons act as left/right click, and a rotary encoder scrolls. It includes automatic deep sleep, wake-on-button and battery percentage reporting to the paired device.

> Special credit to the **HijelHID_BLEMouse** library and its creator. This project would not be possible without it.

---

## Features

- **Gyro-controlled cursor** using an MPU6050 (yaw and pitch motion mapped to X/Y)
- **Left and right click** buttons
- **Scroll wheel** using a rotary encoder (HW-040)
- **Pause button**: pressing the encoder switch freezes the cursor so you can reposition your hand
- **Auto calibration** of gyro offsets at every boot (200 samples)
- **Dead-zone, smoothing and speed limiting** for stable, jitter-free pointing
- **Click freeze**: cursor movement is suppressed for 150 ms around a click so pressing a button doesn't nudge the pointer
- **Deep sleep** after 15 seconds without motion, with wake-up from a button press
- **Battery level** read through a resistor divider and sent to the host as the BLE battery percentage
- Works on any device that supports BLE HID mice (Windows, Android, Linux, macOS, iOS with AssistiveTouch)

---

## Block diagram

```mermaid
flowchart LR
    BAT[LiPo battery] --> DIV[100k / 100k divider]
    DIV -->|GPIO2 ADC| MCU
    IMU[MPU6050 gyro] -->|I2C: SDA GPIO8, SCL GPIO9| MCU
    ENC[HW-040 encoder] -->|CLK GPIO10, DT GPIO20, SW GPIO21| MCU
    SW1[Left button] -->|GPIO0| MCU
    SW2[Right button] -->|GPIO1| MCU
    SW1 & SW2 -.->|wake-up net| WK[GPIO5]
    WK --> MCU
    MCU[ESP32-C3 SuperMini] -->|BLE HID| HOST[PC / Phone / Tablet]
```

---

## Hardware

| Qty | Part | Notes |
|-----|------|-------|
| 1 | ESP32-C3 SuperMini | Main MCU with BLE |
| 1 | MPU6050 module | Gyro/accelerometer (I2C address `0x68`) |
| 1 | HW-040 rotary encoder | Scroll wheel + push switch |
| 2 | SMD tactile switch 4.5 x 4.5 x 5.5 mm | Left and right click |
| 2 | 100 kΩ resistor | Battery voltage divider (1:1) |
| 1 | LiPo battery (3.7 V) | Plus charger/boost circuitry of your choice |

### Pin mapping

| Function | ESP32-C3 pin | Notes |
|----------|--------------|-------|
| MPU6050 SDA | GPIO8 | I2C |
| MPU6050 SCL | GPIO9 | I2C |
| Encoder CLK | GPIO10 | Internal pull-up |
| Encoder DT | GPIO20 | Internal pull-up |
| Encoder SW (pause) | GPIO21 | Internal pull-up, active LOW |
| Left button | GPIO0 | To GND, internal pull-up |
| Right button | GPIO1 | To GND, internal pull-up |
| Wake-up pin | GPIO5 | Joined to the button nets (see below) |
| Battery sense (ADC) | GPIO2 | From the 100k/100k divider |
| MPU6050 / encoder VCC | 3V3 | |
| Grounds | GND | |

### Schematic notes

- **Wake-up:** the schematic ties GPIO5 (`wakeup`) to the `gpio0` and `gpio1` nets, so pressing **either** click button pulls GPIO5 low and wakes the chip from deep sleep. All three pins are RTC-capable on the ESP32-C3.
- **Battery divider:** `LiPo+ → R1 (100k) → GPIO2 → R2 (100k) → GND`. With a 1:1 divider the ADC sees half the battery voltage (max about 2.1 V at 4.2 V), which is why the code multiplies the reading by 2.

The schematic is in [`docs/`](docs/) (EasyEDA export).

---

## How it works

1. **Boot and calibration.** The MPU6050 is woken up and 200 gyro samples (about 2 s) are averaged to get the zero-rate offsets. **Keep the device still during this time.**
2. **Battery read.** The battery voltage is measured on GPIO2 and converted to a percentage (3.3 V = 0 %, 4.2 V = 100 %), which is passed to the BLE library at startup.
3. **BLE pairing.** The device advertises as `JT AIR MOUSE`. Until it is paired, no mouse output is produced (the idle/sleep timer still runs).
4. **Cursor movement.** Offset-corrected gyro readings pass through a dead zone, a gain, an exponential smoothing filter and a clamp:
   - horizontal movement comes from the gyro **Z** axis
   - vertical movement comes from the gyro **X** axis
5. **Buttons and scroll.** Button edges send press/release events; each encoder detent sends a scroll step.
6. **Idle sleep.** If there is no motion, click or scroll for `IDLE_TIMEOUT` (15 s), the ESP32-C3 enters deep sleep. Pressing a button wakes it, and it reboots and recalibrates (keep it still again).

---

## Controls

| Action | Result |
|--------|--------|
| Move / rotate the device | Moves the cursor |
| Left button | Left click (hold to drag) |
| Right button | Right click |
| Rotate the encoder | Scroll up / down |
| Hold the encoder switch | Pause cursor movement |
| Leave idle for 15 s | Deep sleep |
| Press a button while asleep | Wake up |

---

## Software setup

### 1. Arduino IDE

1. Install the **esp32 by Espressif Systems** board package.
2. Select board **ESP32C3 Dev Module** (or *Nologo ESP32C3 Super Mini* if available).
3. Set **USB CDC On Boot: Enabled**. This is important: GPIO20/21 are the default UART pins on the ESP32-C3, and this design uses them for the encoder, so serial output must go over USB.
4. Install the **HijelHID_BLEMouse** library (from the Library Manager or from its GitHub repo).

### 2. Project layout

The Arduino IDE joins **every** `.ino` file in a sketch folder into a single program, so keep only one `.ino` per folder, and name the folder after it:

```
AIR_MOUSE/
└── AIR_MOUSE.ino
```

### 3. Upload

Connect the board over USB, select the COM port and upload. Open the Serial Monitor at **115200 baud** to see the debug messages (wake-up cause, calibration, pairing status, sleep notice).

### 4. Pair

Open Bluetooth settings on your device and pair with **JT AIR MOUSE**.

---

## Tuning

All the values below are in `AIR_MOUSE.ino`.

| Setting | Default | What it does |
|---------|---------|--------------|
| `MOVEMENT_THRESHOLD` | `350` | Gyro raw units counted as "moving" for the idle timer (about 2.7 °/s at the default ±250 °/s range) |
| `IDLE_TIMEOUT` | `15000` ms | Time without activity before deep sleep |
| `deadzone_threshold` | `350` | Ignores small gyro noise or drift |
| `sensitivity` | `0.004` | Cursor speed, higher is faster |
| Smoothing | `0.4 / 0.6` | Weight of old vs new value, lower old weight is more responsive |
| Minimum movement | `1.5` | Smoothed values below this are zeroed to stop jitter |
| Clamp | `±35` | Maximum counts sent per update |
| Click freeze | `150` ms | Cursor lock after a button change |

If the cursor moves the wrong way for how you hold the device, swap or negate the axes in the `dx` / `dy` lines.

---

## Troubleshooting

- **`redefinition of ...` errors on compile:** there are two `.ino` files in the sketch folder. Remove the extra one.
- **`'mouse' was not declared in this scope`:** the `HijelBLEMouse` object must be global (this project uses a global pointer created in `setup()` after the battery is read).
- **Cursor drifts at rest:** keep the device still while booting, or raise `deadzone_threshold`.
- **No serial output / encoder behaves oddly:** enable **USB CDC On Boot**.
- **Wakes up on its own or never goes to sleep properly:** make sure the wake pin is high when idle. Adding an external pull-up (about 100 kΩ) on GPIO5 can help since internal pull-ups may not hold in deep sleep.
- **Battery percentage looks wrong:** check the divider ratio. If it isn't 1:1, change the `2.0` multiplier in `readBatteryPercent()`.

---

## Known limitations and ideas

- The battery level is measured **once at startup/wake**, not continuously.
- The divider draws roughly 20 µA from a full battery all the time, including during deep sleep. Higher resistor values or a MOSFET switch would reduce this.
- The exported schematic does not show the ESP32-C3's `5V` / `3V3` / `GND` pins wired to the rails, nor the battery charging and power path. Add these (for example a TP4056-style charger with the LiPo feeding the 5V/VIN pin) before ordering a PCB.
- Ideas: low-battery warning, adjustable sensitivity from the encoder, 3D-printed ring or handheld enclosure.

---

## Credits

- **HijelHID_BLEMouse** library and its author, for the BLE HID mouse implementation.
- Project by **JT Electronic**.

