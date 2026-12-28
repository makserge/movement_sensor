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
| Ambient light    | GPIO3  | Photodiode (D1) + 470 kΩ (R5)             | ADC, 0 dB attenuation (reads up to about 0.75 V). Voltage rises with light; about 0.02 V in the dark. Salvaged from a night-light, part number unknown; the schematic uses a BP104 symbol as a stand-in |
| PIR sensor       | GPIO0  | AM312 mini PIR module (J7)                | Digital input, no internal pull resistor set. "PIR Motion Raw" is the pin itself, "PIR Motion Sensor" stays on for the hold time of the period after it |
| Touch            | GPIO1  | TTP223 capacitive touch module (J8)       | Digital input, no internal pull resistor set, debounced. Mounted directly behind the enclosure wall |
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
  through R5 makes the GPIO3 voltage rise with light. At 0 dB
  attenuation the C3's ADC reads up to about 0.75 V: fine steps in dim
  light, while daylight saturates the reading.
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

Everything runs on the board. Home Assistant is only needed to change
the settings, and is the fallback clock if NTP cannot be reached.

| Situation | Lamp |
|---|---|
| Dark and motion, day or evening | full power (both channels) |
| Dark and motion, morning, night or clock not set | low power (low channel) |
| Already on | keeps its level, also when the period or the daylight changes |
| No motion for the time of the period (below) | off; at full power the last 45 s are low, as a warning |
| Motion or a touch during the warning | full power again, for the whole time again |
| The ceiling light goes off | waits 20 s, then comes on only if there is motion |
| Short touch | on (level for the period) or off |
| Long touch (0.8 s) | swaps low and full; if the lamp is off, switches it on at the other level |
| Switched off by hand | stays off until nobody has moved for 5 min (1 h at most) |
| Switched on by hand | stays on until nobody has moved for 30 min (after 4 h it goes on as an automatic lamp) |

### Periods of the day

They follow sunrise and sunset at `latitude` / `longitude`.

| Period | From | Stays on without motion | Level |
|---|---|---|---|
| Morning | 1 h before sunrise, not before 05:00 and not after 06:00 | 5 min | low |
| Day | 1 h after sunrise | 15 min | full |
| Evening | 1 h before sunset | 5 min | full |
| Night | 1.5 h after sunset, not before 22:00 | 2 min | low |

All these times are settings in Home Assistant. "Day Period" shows the
period the lamp is in. When a period with a shorter time begins, a lamp
that has already waited longer gets the 45 s warning and then goes off. Without a valid clock the
lamp uses low power and the evening time.

Details:

- **Motion** means the PIR pin is high, not that it has just gone high:
  steady motion may give one long signal.
- **A short touch in the first 2 s** after the lamp came on by itself is
  ignored. You were reaching for the switch in the dark. A short touch
  acts when the finger leaves, a long one while it is still there.
  Another touch within 1.5 s of the last one is ignored.
- **Dark or bright** is judged only while the lamp is off, from a 10 s
  average. There are two pairs of limits. By day (sun above the horizon)
  the lamp also comes on at dusk and on dull days. At night the ceiling
  light is enough to keep it off. When the pair changes, the present
  light is judged again; a lamp that is on stays on.
- **Around sunrise and sunset** the ceiling light alone still counts as
  dark by the day limits, so the lamp may come on together with it.
- **The sun** is calculated on the board from the clock and from
  `latitude` / `longitude` at the top of the YAML. The default is a rough
  point in the middle of Germany; put in your own place. Without a valid
  clock the night limits apply.
- **After the lamp goes off** the sensor needs about 2.5 s; motion seen in
  that time is remembered.
- **A sudden change** of 0.008 V or more, from one side of the limits to
  the other, is noticed within about a second instead of 10 s. So the lamp
  does not come on when you have just switched on the ceiling light, and
  when you switch it off, the lamp waits 20 s. A touch works at once even
  then. If such a fall is missed, the lamp just comes on a few seconds
  later for somebody who is still there.
- **Home Assistant**: "Low LED Light" and "High LED Light" go through the
  same logic and count as switching by hand. "Light Mode" and "Light
  Reason" show what the firmware is doing.

### Touch sensor

| What you do | What happens |
|---|---|
| Short touch, lamp off | switches it on at the level for the period: both channels by day and in the evening, only the low channel otherwise |
| Short touch, lamp on | switches it off, both channels |
| Hold for about a second (0.8 s), lamp on | swaps the level: low becomes full, full becomes low |
| Hold for about a second, lamp off | switches it on at the other level than a short touch would |

Holding is for the cases where the period gives the wrong level, for
example when you want full light at night. A touch also works when
the room is bright. How long the lamp then stays on or off is in the
table above under "by hand".

### Settings in Home Assistant

They are stored on the board and survive a restart (a change is written
within about a minute). Once changed, the defaults at the top of the
YAML no longer apply to them.

| Setting | Default | Meaning |
|---|---|---|
| Day Dark Limit / Day Bright Limit | 0.040 / 0.048 V | sun above the horizon: dark at or below the first, bright at or above the second |
| Night Dark Limit / Night Bright Limit | 0.025 / 0.029 V | the same for the rest of the time |
| Hold Time Morning / Day / Evening / Night | 5 / 15 / 5 / 2 min | time without motion before the lamp goes off |
| Morning Before Sunrise, Morning Earliest, Morning Latest | 1 h, 05:00, 06:00 | start of the morning. Hours, 5.5 is 05:30 |
| Day After Sunrise | 1 h | start of the day |
| Evening Before Sunset | 1 h | start of the evening |
| Night After Sunset, Night Earliest | 1.5 h, 22:00 | start of the night |
| Light also when the room is bright | off | on: the day limits apply at night too, so the lamp also comes on with the ceiling light. In good daylight it still stays off |

The other timings are `substitutions` at the top of the YAML.

### Tuning the light limits

"Ambient Light Level" is the sensor voltage, published every 10 s. Look
at it only while the lamp is off: the lamp itself adds about 0.09 V. The
defaults come from one week of readings in one kitchen in December:

| Light | Volts |
|---|---|
| Night, everything off | 0.018-0.022 |
| Evening, ceiling light on | 0.031-0.036 |
| Day, 10-15 h | mostly 0.045-0.065 |

Between two limits the last judgement stays, so no steady light should lie
there:

- **Night limits**: both between "everything off" and "ceiling light on".
- **Day limits**: the dark one at the light in which you want the lamp on
  a dull day, the bright one a little above it.

The averaged reading wavers by a few thousandths of a volt; keep that much
distance. After a restart or a changed limit a value between the two
counts as dark, after a change between day and night as bright.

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

## Testing the logic without the board

`python3 test/run.py` takes the marked code out of the YAML, compiles it
with small stand-ins for ESPHome and runs it against a simulated clock,
PIR, light sensor and finger. It needs Python 3 and `clang++` (or set
`CXX`). It does not check the YAML against ESPHome; for that, run
`esphome config` or compile it as described above.

## First setup, step by step

Settings and sensors are on the device page in Home Assistant: Settings →
Devices & services → ESPHome → Movement Sensor. The limits and times are
under "Configuration", "PIR Motion Raw" is under "Diagnostic". Changes
work at once, without flashing.

### 1. Install the firmware

1. Open the ESPHome dashboard, then "Edit" on the lamp's card.
2. Replace the whole text with `config/esphome/esphome-web-889c5c.yaml`.
3. Put your own place into `latitude` and `longitude` at the top.
4. Save, then Install → Wirelessly, and wait for the device to come back.

Settings of an older firmware (such as "Light Hold Time") may stay behind
as unavailable entities; delete them.

### 2. Check the time and the period

"Day Period" must show morning, day, evening or night as in the table
under "Periods of the day". "no clock" means that neither NTP nor Home
Assistant has given the time yet.

### 3. Set the light limits

Read "Ambient Light Level" only while the lamp is off, a minute after the
light in the room has changed.

1. In the evening with everything off, note the value (for example 0.020 V).
2. Switch on the ceiling light and note it again (for example 0.033 V).
3. "Night Dark Limit": a little above the first value (0.025).
   "Night Bright Limit": a little below the second (0.029).
4. On a dull day, when you would want the lamp, note the value. Set "Day
   Dark Limit" to it or slightly above, "Day Bright Limit" 0.008 higher.

### 4. Try it

| Do | Expect |
|---|---|
| Walk in while it is dark | the lamp comes on; low in the morning and at night |
| Leave the room | it goes off after the time of the period |
| Touch it off, stay | "Light Reason": manual off |
| Then stay away for 5 minutes | it works by itself again |
| Switch the ceiling light on at night, walk in | it stays off ("auto: bright") |

### 5. Adjust

| Problem | Change |
|---|---|
| Goes off while you are there | longer "Hold Time" for that period |
| Does not come on although it is dark | raise the dark limit of that time (step 3) |
| Comes on with the ceiling light on at night | lower "Night Dark Limit" |
| Low power starts too early or too late | "Night Earliest", "Night After Sunset" |

"Light Reason" says why the lamp is on or off. If something is wrong,
export "Light Reason", "Day Period", "Ambient Light Level" and "PIR Motion
Raw" from the History page.
