# G3061 hotplate firmware

**English** · [Українська](README.uk.md)

Open firmware for the **G3061 PD65W** mini hotplate (STC8H3K64S2 MCU, USB‑C PD, 128×32 OLED, two buttons).
This is a fork of [gxcreator/g3061-hotplate-fw](https://github.com/gxcreator/g3061-hotplate-fw), which ports the original
Keil firmware to SDCC. The fork adds a new Ukrainian interface, reflow profiles, calibration from the buttons,
extra safety checks and faster screen updates. It has been tested on the purple-PCB revision.

<img src="docs/hotplate-new-ui.jpg" width="420" alt="G3061 with this firmware: Sn63Pb37 solder melting at 183 °C">

> [!WARNING]
> Flashing replaces the factory firmware for good. STC chips cannot be read back, so there is no way to back
> the factory firmware up. Some G3061 units use a different MCU (CMS8S5897). This firmware will not run on those,
> so check the chip marking first.

## Contents

- [What's new compared to upstream](#whats-new-compared-to-upstream)
- [Screens](#screens)
- [Buttons](#buttons)
- [Menu and settings](#menu-and-settings)
- [Reflow profiles](#reflow-profiles)
- [Protection](#protection)
- [Hardware](#hardware)
- [Flashing](#flashing)
- [Temperature calibration](#temperature-calibration)
- [Building from source](#building-from-source)
- [Original project files](#original-project-files)
- [Credits and license](#credits-and-license)

## What's new compared to upstream

- New interface in Ukrainian: large digits, target, state, supply voltage, power bar, and a temperature graph mode.
- Simpler buttons, with an explicit **save** or **cancel** for every value you edit.
- **Two reflow profiles**, Sn63Pb37 and Sn42Bi58, editable from the menu and shown on screen with a circled number and stage.
- **Calibration** (scale and offset) set from the buttons, so you never need to reflash or open the case.
- **Safety:**
  - The heater shuts off on a sensor fault or above 360 °C.
  - A heater guard trips if the plate does not warm up at full power, for example when the sensor has come loose.
  - A low-supply warning shows on a plain 5 V USB source.
- OLED partial updates: only the changed columns are sent.
- Repaired host tests (`make test`, `make test-sanitize`) and a screen preview generator (`make preview`).

## Screens

These are rendered by `make preview` from the real UI code.

| | |
|---|---|
| ![Heating](docs/screens/01_home_heating.png) Heating towards the target | ![Holding](docs/screens/02_home_holding.png) Holding the target |
| ![Off, low supply](docs/screens/03_home_low_supply.png) Off, on a 5 V source (“low supply”) | ![Graph](docs/screens/04_home_graph.png) Graph mode |
| ![Menu](docs/screens/05_menu_top.png) Main menu | ![Profiles](docs/screens/06_profiles.png) Profile selection |
| ![Profile params](docs/screens/08_params_1.png) Profile ① parameters | ![Edit](docs/screens/09_edit_soak_time.png) Editing a value |
| ![Preheat](docs/screens/10_profile_preheat.png) Profile ①: preheat, elapsed time | ![Soak](docs/screens/11_profile_soak.png) Profile ①: soak |
| ![Peak](docs/screens/12_profile_peak.png) Profile ①: peak | ![Cool](docs/screens/13_profile_cool.png) Profile ①: cooling |
| ![Done](docs/screens/14_profile_done.png) Profile finished | ![Profile 2](docs/screens/15_profile2_ready.png) Profile ② selected, not started |
| ![Calibration](docs/screens/17_edit_calibration.png) Calibration (scale) | ![Offset](docs/screens/18_edit_offset.png) Temperature offset |
| ![Saved](docs/screens/19_saved.png) “Saved” after confirming | ![Sensor fault](docs/screens/20_fault_sensor.png) Sensor fault |
| ![Heating fault](docs/screens/21_fault_heating.png) Heating fault | ![Original UI](docs/screens/original_home_hold.png) For comparison: the original UI |

## Buttons

**+** is the LEFT button (P3.2) and **−** is the RIGHT button (P3.3). Holding **+** or **−** repeats after 0.5 s;
after 2.5 s it steps by 10.

| Where | Action | Result |
|---|---|---|
| Main screen | **+** / **−** | Change the target temperature (plain mode only) |
| | both, short press | Plain mode: heater on/off. Profile: start/stop the profile |
| | both, hold 1 s | Open the menu |
| Menu | **+** / **−** | Next/previous item (wraps around) |
| | both, short press | Open the item, select a profile, or toggle the screen mode |
| | both, hold 1 s | Back to the main screen |
| Editing a value | **+** / **−** | Change the value |
| | both, short press | **Save**; “Збережено” (Saved) appears |
| | both, hold 1 s | **Cancel** and restore the old value |

Settings go to EEPROM once all buttons are released, and never while a value is open for editing.

## Menu and settings

| Menu item (on screen) | Meaning | Range | Default |
|---|---|---|---|
| Профіль | Mode: Звичайний (plain), Sn63Pb37, Sn42Bi58, plus the profile parameters | — | Звичайний |
| Коеф. P / I / D | PID gains | 0…1000 | 112 / 4 / 160 |
| Макс. темп. | Highest target; also caps the profiles | 200…350 °C | 350 |
| Мін. темп. | Lowest target | 0…200 °C | 0 |
| Калібр. | Calibration scale | 70.0…130.0 % | 98.0 % \* |
| Зсув темп. | Calibration offset | −30…+30 °C | +2 °C \* |
| Екран | Main screen: Цифри (digits) or Графік (graph) | — | Цифри |
| Вихід | Exit | — | — |

\* The calibration defaults were measured on the author's plate (see [Temperature calibration](#temperature-calibration)).
Other plates may differ: check yours with solder and adjust.

## Reflow profiles

Pick a profile under **Профіль**. The main screen then shows its circled number, the current stage and the
elapsed time. A short press on both buttons starts it; another short press stops it.

| Stage (on screen) | What happens |
|---|---|
| ПРОГРІВ (preheat) | The target ramps from the current temperature to “Прогрів до” over “Час прогріву” |
| ВИТРИМКА (soak) | The target ramps on to “Витримка до” over “Час витримки” |
| ОПЛАВЛ. (reflow) | The target jumps to the peak; this stage waits until the plate is within 3 °C of it, for at most 180 s |
| ПІК (peak) | The peak is held for “Час піку” |
| ОХОЛОД. (cooling) | The heater is off until the plate drops below 50 °C |
| ГОТОВО (done) | Finished |

| Parameter | ① Sn63Pb37 | ② Sn42Bi58 |
|---|---|---|
| Preheat to / time | 150 °C / 75 s | 100 °C / 60 s |
| Soak to / time | 165 °C / 60 s | 130 °C / 75 s |
| Peak / time | 215 °C / 20 s | 170 °C / 10 s |

Both profiles can be edited under **Профіль → Параметри ①/②**. No stage ever exceeds **Макс. темп.**

## Protection

- **Sensor fault (ПОМИЛКА ДАТЧИКА):**
  - Triggers when the sensor is open or shorted, when the raw reading reaches 360 °C, or when the reference or supply readings are implausible.
  - The heater turns off and stays off until you remove power.
- **Heating fault (ПОМИЛКА НАГРІВУ):**
  - Triggers when the heater runs at ≥ 95 % power from ≥ 15 V below 120 °C, but the plate does not warm by 5 °C within 60 s.
  - The usual cause is a sensor that has lost contact with the plate.
- **Low supply (Мало живлення):** blinks below 15 V. A plain USB 5 V source cannot heat the plate; use a USB‑C PD charger that supplies 20 V (65 W).

## Hardware

### Purple PCB, PD65W (tested)

Three-board stack, steel top plate with countersunk screws, white printed case.

| Item | Found |
|---|---|
| MCU | STC8H3K64S2, TSSOP20 |
| PD sink | CH224K (20 V max) |
| Heater MOSFET | NCE6050KA |
| Sensor | PT100 with a 500 Ω pull-up: 89.7 Ω measured in circuit at room temperature, about 109 Ω on its own |
| UART pads | RXD, TXD, GND, +3.3V, labelled, below the MCU |

![Purple board MCU and UART pads](docs/purple-rev-mcu.jpg)

Pin assignments (`src/board.h`):

| Function | Pin / channel | Configuration |
|---|---|---|
| Heater | P3.4 | Active high |
| LEFT (+) / RIGHT (−) buttons | P3.2 / P3.3 | Active low |
| OLED SCL / SDA | P3.5 / P3.6 | Software I2C, SSD1306 128×32 |
| OLED reset | P2.3 | Push-pull |
| Supply / temperature | P1.0 / P1.1 (ADC0 / ADC1) | High-impedance inputs |
| Internal reference | ADC15 | BGV from the chip's factory data |

The firmware expects a **PT100**. Some hotplate variants use a PT1000; those need a different table in `src/temperature.c`.

## Flashing

### What you need

- A USB‑UART adapter at **3.3 V** logic (CH340, CP2102 or FT232).
- A **1N4148** diode (any small-signal silicon diode works, including the glass type).
- A USB‑C PD charger to power the hotplate.
- The firmware file `HeatingPlate-PD.hex`. Download it from [Releases](../../releases) or build it yourself.

### Wiring

![Flashing wiring](docs/flash-wiring.svg)

- Solder the wires to the UART pads below the MCU: **RXD** goes to MCU pin 11 (P3.0), **TXD** to pin 12 (P3.1).
- Put the diode between adapter TXD and board RXD, with the **band (cathode) towards the adapter**. Without it,
  the adapter powers the chip through its TXD line (the screen stays lit at about 2.8 V), and the chip never sees
  a clean power-up.
- **Do not connect 3.3 V.** The 3.3 V output of a CH340 adapter sags under the board's load, and the connection
  then fails with “Connect fail” or “ClearCommError”. Power the board from its USB‑C port instead.

### Windows, stcgal (tested)

1. Install Python 3 from python.org.
2. Open PowerShell and install stcgal:
   ```
   python -m pip install stcgal==1.10
   ```
3. Find the adapter's COM port in Device Manager (for example `COM8`).
4. Unplug the USB‑C cable from the hotplate.
5. Start the flashing, from the folder that contains the `.hex` file:
   ```
   python -m stcgal -P stc8d -t 45000 -b 9600 -p COM8 HeatingPlate-PD.hex
   ```
6. When stcgal prints `Waiting for MCU, please cycle power`, plug the USB‑C cable back in.
7. Wait for the write to finish. The hotplate restarts on its own with the new firmware.

`-t 45000` trims the internal clock to 45 MHz, the frequency the firmware is built for.

> [!IMPORTANT]
> Flashing also **erases the settings**, including PID, calibration and profiles, which return to their defaults.
> If you have calibrated your plate to values other than the defaults (98.0 % / +2 °C), write them down before
> updating and enter them again afterwards.

### Linux

```bash
python3 -m venv ~/.venvs/stcgal && ~/.venvs/stcgal/bin/pip install stcgal==1.10
~/.venvs/stcgal/bin/stcgal -P stc8d -t 45000 -b 9600 -p /dev/ttyUSB0 build/HeatingPlate-PD.hex
```

To read the chip details without writing anything: `stcgal -P stc8d -p <port>`.

### GUI alternative (not tested)

The official STC tools, STC‑ISP and AiCube‑ISP, use the same wiring and power sequence. Select the chip
**STC8H3K64S2**, set the IRC frequency to **45 MHz**, open the `.hex` file, press *Download*, then plug in USB‑C.

## Temperature calibration

The displayed temperature is:

```
shown = 25 + (sensor − 25) × Калібр. + Зсув
```

**Калібр.** (scale) changes the slope, and **Зсув** (offset) shifts the whole scale. At 100.0 % and 0 °C the sensor
reading is shown unchanged. The 360 °C shutdown always uses the raw sensor value.

### Calibrate with solder, not with a thermometer

Measuring the plate surface is harder than it looks. On the author's plate both instruments read low:
- A thermal camera on Kapton tape read 5–7 °C low.
- A thermocouple taped down with Kapton read 14 °C low at 200 °C, because heat flows away along its leads.

Solder melting points are physical constants, and they fall right in the range that matters for soldering:

| Solder | Melts at |
|---|---|
| Sn63Pb37 | 183 °C |
| Sn42Bi58 | 138 °C |

### Procedure

1. Put a small piece of solder wire or a dot of paste in the **centre** of the plate (on Kapton if you like).
2. In plain mode, set the target 8–10 °C below the melting point and wait until the reading settles.
3. Raise the target **1 °C at a time**, waiting about a minute after each step.
4. Note the reading on the screen at the moment the solder turns shiny and flows. This is **D₁** (for 183 °C).
5. If you have the second alloy, repeat the test with a fresh piece to get **D₂** (for 138 °C).

### Calculating the new values

You need the current settings (scale **k**, for example 1.000 for 100.0 %, and offset **o**) and the readings **D₁**, **D₂**.

- **One point (183 °C)** fixes only the offset:
  `new Зсув = o + (183 − D₁)`
- **Two points** fix the scale as well:
  `new Калібр. = k × 45 / (D₁ − D₂)`
  `new Зсув = 158 − (new Калібр. / k) × (D₁ − 25 − o)`

Round the offset to whole degrees, then repeat the test once to confirm.

**Example (the author's plate):**
1. With 98.0 % and −5 °C, Sn63Pb37 melted at a reading of 176–177.
2. The new offset was −5 + (183 − 176) ≈ **+2**.
3. Check with 98.0 % and +2 °C: Sn63Pb37 melted at **182** and Sn42Bi58 at **139**, within ±1 °C at both points.

## Building from source

The build needs SDCC ≥ 4.6.0, make and Python 3 with Pillow (for the preview only). On Windows, use WSL.

```bash
git clone --recurse-submodules https://github.com/Creo2005/g3061-hotplate-fw.git
cd g3061-hotplate-fw
make            # build/HeatingPlate-PD.hex
make test       # host tests (gcc)
make preview    # renders the screens into docs/screens/*.png
```

- Keep `src/crtxinit.asm` in the build and do not add `--no-xinit-opt`.
- The UI font is generated by `tools/gen_ui_font.py` from the public-domain X11 misc-fixed fonts in `tools/fonts/`.
- `make format` / `make format-check` run clang-format.

## Original project files

The [`original/`](original/) folder keeps the files of the original Chinese open-source project
“Mini Heating Plate — USB PD — 8051 MCU — Multi-level Menu”, in its English-translated archive. They are kept unchanged, for reference:

| Path | Contents |
|---|---|
| [`original/firmware-keil/`](original/firmware-keil/) | Original firmware source in C, a Keil µVision C51 project (`HeatingPlate-PD.uvproj`), with its build listings and hex |
| [`original/factory-firmware/`](original/factory-firmware/) | Original author's firmware hex, “Fixing frequent temperature jumps” version |
| [`original/hardware-altium/`](original/hardware-altium/) | Altium Designer schematics and PCBs: control board, heating board, thermal insulation board, bottom and top boards |
| [`original/3d-print/`](original/3d-print/) | STL files for the case middle frame and the buttons |
| [`original/ui-images/`](original/ui-images/) | Original UI bitmaps (BMP) and Photoshop sources (PSD) |
| [`original/Mini_Heating_Plate_English.7z`](original/Mini_Heating_Plate_English.7z) | The whole archive as received |

See [`original/README.md`](original/README.md) for details.

## Credits and license

- Original hardware and Keil firmware: the authors of the Chinese project “Mini Heating Plate — USB PD — 8051 MCU”.
  The Keil project files name them “XiaoO and XiaoQ”.
- SDCC port: [gxcreator/g3061-hotplate-fw](https://github.com/gxcreator/g3061-hotplate-fw).
- MCU library: [IOsetting/FwLib_STC8](https://github.com/IOsetting/FwLib_STC8).
- Fonts: X11 misc-fixed 6×10 and 5×8 (public domain).

The upstream repository does not specify a license, and the original project files keep the terms of their authors.
