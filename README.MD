# Movement Sensor

ESPHome firmware for a ceiling/wall-mounted movement sensor combining a
PIR sensor and a touch override switch, driving a two-stage LED light
(low / high).

## Hardware

Board: ESP32-C3 SuperMini (U1), esp-idf framework. The mains side
(fuse, two 5 V AC-DC modules, both opto-triacs) and the low-voltage
side share one board; PS1 and the opto-triacs isolate the low-voltage
side from mains. The AC-DC modules are no-name parts; the schematic
uses the HLK-10M05 symbol as a stand-in for both. The KiCad project is
in `schematics/movement_sensor/`.

| Function         | Pin    | Component                                 | Notes |
|------------------|--------|-------------------------------------------|-------|
| Ambient light    | GPIO3  | Photodiode (D1) + 470 kΩ (R5)             | ADC, 12 dB attenuation. Voltage rises with light; about 0.02 V in the dark. Salvaged from a night-light, part number unknown; the schematic uses a BP104 symbol as a stand-in |
| PIR sensor       | GPIO0  | AM312 mini PIR module (J7)                | Digital input, internal pull-down. Firmware holds presence 5 min after the last pulse |
| Touch            | GPIO1  | TTP223 capacitive touch module (J8)       | Digital input, internal pull-down, debounced. Mounted directly behind the enclosure wall |
| Low LED channel  | GPIO8  | AQH3223 opto-triac (U2) via 150 Ω (R1)    | Switches mains to a second 5 V AC-DC module (PS2), whose output powers LED1. GPIO8 is a strapping pin; the SuperMini's onboard LED on it is active-low, so it is lit while the low channel is off |
| High LED channel | GPIO10 | AQH3223 opto-triac (U4) via 150 Ω (R2)    | Switches mains directly to LED2 |

### Wiring scheme

Mains enters at J1: pin 1 must be live, pin 2 neutral. Live passes
through a 0.3 A time-lag fuse (F1) that protects everything on the board,
including both switched loads. Swapping L and N would put the fuse and
both triacs in the neutral, leaving the loads live when "off".

- **Power** — 5 V AC-DC module (PS1) output → SuperMini 5V pin; PS1 V− →
  SuperMini GND, the common ground for everything below. The SuperMini's
  3V3 pin powers all three sensors.
- **Photodiode (D1)** — cathode → 3V3, anode → GPIO3, 470 kΩ (R5)
  from GPIO3 to GND. The diode is reverse-biased, so its photocurrent
  through R5 makes the GPIO3 voltage rise with light. At 12 dB
  attenuation the C3's ADC reads up to about 2.5 V, so bright daylight
  saturates the reading.
- **PIR (AM312, J7)** — pin 1 VCC → 3V3, pin 2 OUT → GPIO0, pin 3 → GND.
- **TTP223 (J8)** — pin 1 VCC → 3V3, pin 2 I/O → GPIO1, pin 3 → GND.
  Module pin order varies between boards, so wire it by its labels.
- **Low channel (U2)** — GPIO8 → 150 Ω (R1) → pin 2 (LED anode, +);
  pin 1 (LED cathode, −) → GND. Triac output: pin 8 → fused live, pin 6
  → PS2's live input; PS2 neutral → neutral. PS2's 5 V output → LED1
  (J2 pin 1 +5 V, pin 2 0 V). That output is isolated and is not
  connected to the logic ground.
- **High channel (U4)** — GPIO10 → 150 Ω (R2) → pin 2 (LED anode, +);
  pin 1 (LED cathode, −) → GND. Triac output: pin 8 → fused live, pin 6
  → LED2 (J3 pin 2); J3 pin 1 → neutral.

Notes:

- Keep the sensors on 3V3. The ESP32-C3's GPIOs are not 5 V tolerant,
  and the TTP223 and photodiode drive their pins up to their supply
  voltage.
- The opto-triac LEDs draw about (3.3 V − 1.2 V) / 150 Ω ≈ 14 mA,
  above the AQH3223's 10 mA maximum trigger current but without much
  margin.
- F1 is a time-lag (T) fuse, so it rides through the short inrush of
  several amps that the AC-DC modules and LED drivers draw at switch-on.
  It carries PS1, PS2 and LED2 together; keep their combined
  steady-state current well below 0.3 A.
- The PIR sits a few centimetres from the SuperMini's antenna; there is
  no room to move it further. If it false-triggers (presence on with
  nobody there), lower the Wi‑Fi transmit power with
  `wifi: output_power:` (e.g. `8.5dB`) and add 100 nF plus 10 µF
  across its supply pins.
- Disconnect mains before opening the enclosure or plugging USB into
  the SuperMini, and never power it from USB and PS1 at the same time.
- The KiCad symbol for the SuperMini has no pin numbers on its 5V, GND
  and 3V3 pins, so KiCad can't tell them apart (ERC reports a duplicate
  pin). The drawing is right, but a PCB made from it wouldn't get those
  three connections right.

## Lighting logic

`evaluate_lights` is the only place that switches the outputs. It runs
every second and on every PIR, touch or Home Assistant input, and it
turns lights off as well as on. Thresholds, hours and timeouts are
`substitutions` at the top of the YAML.

- **Auto** (default): with motion (held 5 min after the last PIR pulse)
  and a dark room, the low LED turns on; the high LED is added 07:00–09:00
  and 18:00–22:00. Night (22:00–07:00) is low only, and the high LED is
  dropped at 22:00 even if the light is already on. An invalid clock
  counts as night; Home Assistant time is the fallback for NTP.
- **Dark/bright** is decided only from lamp-off readings (dark at or
  below 0.05 V, bright again at 0.10 V), so the lamp never sees its own
  light and the decision is ready the instant the PIR fires. While an
  auto light is on, a sustained 0.30 V rise above the lamp-lit reading
  (2 min) counts as daylight and turns it off.
- **Touch** while on → *Manual Off* until the room has been empty
  (no motion for 5 min), at most 60 min. Touch while off → *Manual On*
  (low only at night); it ends 30 min after the room is empty, at most
  after 4 h.
- **Home Assistant**: "Low/High LED Light" go through the same logic and
  set Manual On / Manual Off. "Light Mode" and "Light Reason" show what
  the firmware is doing and the hour it thinks it is.

## Installing / building with Home Assistant

1. **Prerequisites**
   - The ESPHome add-on installed in Home Assistant (Settings →
     Add-ons → Add-on Store → search "ESPHome"), *or* the standalone
     `esphome` CLI if you build outside HA. Either way you need ESPHome
     `>= 2026.4.0` (this config's `min_version`).
   - A `secrets.yaml` (in the ESPHome add-on's config folder, or next
     to this YAML for the CLI) containing:
     ```yaml
     wifi_ssid: "your-ssid"
     wifi_password: "your-password"
     ```

2. **Add this YAML as a new device** in the ESPHome dashboard (⋮ menu
   → "New Device" → skip the wizard and paste this file over the
   generated one, or point the dashboard at this file directly if
   building via CLI/git-synced config folder).

3. **Compile and flash.** In the ESPHome dashboard: Install → choose
   "Plug into this computer" for the first flash (USB, with mains
   disconnected), then "Wirelessly" for subsequent OTA updates. Via
   CLI: `esphome run config/esphome/esphome-web-889c5c.yaml`.

4. **Home Assistant discovery.** Once flashed and connected to
   Wi-Fi, the device advertises itself over mDNS/the ESPHome native
   API (the `api:` block). Home Assistant's ESPHome integration
   auto-discovers it (Settings → Devices & Services → you should see
   a discovered "Movement Sensor" card to add — if not, add it
   manually with Settings → Devices & Services → Add Integration →
   ESPHome → enter the device's IP). All entities appear grouped
   under that one device automatically — no separate HA-side
   configuration required.

## Building locally on Windows

The ESPHome CLI can compile the firmware on a Windows PC, which is a
quick way to check a YAML change before flashing from Home Assistant.

1. Install ESPHome into a virtual environment in the project root:
   `python -m venv .venv`, then `.venv\Scripts\pip install esphome`.
2. Copy the YAML into a short folder such as `build\`, next to a
   `secrets.yaml`. Dummy Wi-Fi values are enough for a compile check;
   use the real ones if you will flash the result.
3. Compile from **PowerShell or cmd**, not Git Bash: ESP-IDF's tool
   installer refuses to run under MSYS. Point the toolchain at a short
   path, because its nested folders exceed Windows' 260-character limit
   unless long paths are enabled:

   ```powershell
   $env:ESPHOME_ESP_IDF_PREFIX = 'C:\dev\idf'
   .venv\Scripts\esphome compile build\esphome-web-889c5c.yaml
   ```

   The first compile downloads the ESP-IDF toolchain (about 1.5 GB).
   To flash over the network instead, use `esphome run` in place of
   `esphome compile`.
