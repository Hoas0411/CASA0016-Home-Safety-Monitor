# CASA0016 Home Safety Monitor

A small box with a friendly face that watches over an older person living alone in the UK.
It checks the air and the room temperature, notices daily activity, alarms locally with
lights and a buzzer, and publishes its latest readings over MQTT so family members can
follow it on a phone or computer.

![The finished monitor at home](images/photos/photo_01_device_at_home.jpg)

![Inside the box](images/photos/photo_03_inside_top_view.jpg)

**Live web app (installable PWA):** https://hoas0411.github.io/CASA0016-Home-Safety-Monitor/

---

## What it does

| LED | Pin | Sensor | Alarm when |
|---|---|---|---|
| Red – **Gas** | D10 | MICS6814 (RED channel) | Rs/R0 drops below 0.60 (CO / combustion gases) |
| Green – **Activity** | D9 | HC-SR501 PIR | On: motion in the last 10 s. **Blinks with beeps: no movement for 3 hours** (the person may have fallen); only a button press clears it |
| Yellow – **Cold** | D8 | DHT22 | Room below 20 °C (UK advice is at least 18 °C; a little warmer for older people) |
| Blue – **Air** | D7 | SGP30 | TVOC > 660 ppb or eCO₂ > 1500 ppm |

- Buzzer: 3 beeps when a gas, cold, air or no-movement alarm starts, repeated every 30 s.
- Paw button: **short press** clears the no-movement alarm (an "I'm OK" check-in) and pauses the sound (the LED stays on until the problem clears);
  **hold 3 s** puts the box in standby, hold again to wake it.
- Alarms use hysteresis so the LEDs do not flicker around the threshold.
- The local alarms work **with or without WiFi**. The network only adds remote viewing.

## Demo videos

| Test | Video |
|---|---|
| Hold the paw 3 s to power on | [demo_1_power_on_hold_button.mp4](media/demo_1_power_on_hold_button.mp4) |
| Walking past the PIR (green) | [demo_2_activity_walk_past.mp4](media/demo_2_activity_walk_past.mp4) |
| Balcony door open, room below 20 °C (yellow) | [demo_3_cold_alarm_close_door.mp4](media/demo_3_cold_alarm_close_door.mp4) |
| A spray of perfume (blue) | [demo_4_air_alarm_perfume.mp4](media/demo_4_air_alarm_perfume.mp4) |
| Smoke from a blown-out candle (red) | [demo_5_gas_alarm_candle_smoke.mp4](media/demo_5_gas_alarm_candle_smoke.mp4) |

## Photos

| | | |
|---|---|---|
| ![](images/photos/photo_01_device_at_home.jpg) | ![](images/photos/photo_02_device_at_home_wide.jpg) | ![](images/photos/photo_03_inside_top_view.jpg) |
| Device at home | Device at home, wide | Inside, from the top |
| ![](images/photos/photo_04_inside_light_box.jpg) | ![](images/photos/photo_05_inside_head_pir_buzzer.jpg) | ![](images/photos/photo_06_inside_electronics.jpg) |
| LED light box | Head: PIR and buzzer | Electronics |
| ![](images/photos/photo_07_detail_frame_corner.jpg) | ![](images/photos/photo_08_parts_laser_cut_plywood.jpg) | ![](images/photos/photo_09_parts_acrylic_panels.jpg) |
| Frame corner | Laser-cut plywood | Acrylic panels |
| ![](images/photos/photo_10_parts_3d_printed.jpg) | ![](images/photos/photo_11_parts_3d_printed_posts.jpg) | ![](images/photos/photo_12_parts_sensors.jpg) |
| 3D-printed parts | 3D-printed posts | Sensors |
| ![](images/photos/photo_13_parts_leds_mosfets_buzzer_button.jpg) | | |
| LEDs, MOSFETs, buzzer, button | | |

## Testing

Each part was tested on its own first (sketches in `firmware/test_sketches`), then the full system.

| LED driver and power | DHT22 cold test |
|---|---|
| ![LED driver breadboard, MKR, S7V8F5 and LiPo with switch](images/tests/test_led_driver_and_power.jpg) | ![Serial Monitor during the DHT22 cold test](images/tests/test_dht22_cold_serial.jpg) |

Test videos: [button and buzzer](media/tests/test_button_buzzer.mp4) ·
[SGP30 air sensor](media/tests/test_sgp30_air.mp4)

## System overview

```
 sensors ──► Arduino MKR WiFi 1010 ──► LEDs + buzzer (local alarm)
                     │
                     │ WiFi, MQTT (every 10 s and at once on any alarm change)
                     ▼
          broker.hivemq.com (public broker)
                     │ MQTT over secure WebSocket (wss, port 8884)
                     ▼
     Web app / PWA on GitHub Pages ── phone, tablet, laptop
```

Only the **latest** reading matters for this project, so there is no database. The device
publishes with the MQTT *retained* flag, so anyone who opens the app sees the last reading at once.

### MQTT topics

| Topic | Retained | Content |
|---|---|---|
| `casa0016/hoas0411/home-safety/data` | yes | JSON with all readings (below) |
| `casa0016/hoas0411/home-safety/status` | yes | `online`, `standby`, or `offline` (MQTT last will, sent by the broker if the box disappears) |

```json
{"up":512,"power":"on","t":21.4,"rh":47.2,"tvoc":120,"eco2":610,
 "co":0.97,"mics":"ok","motion":false,"last_motion_s":340,
 "alarm":{"gas":false,"cold":false,"air":false,"inactive":false},"paused":false,"rssi":-58}
```

`co` is the MICS6814 RED-channel resistance ratio Rs/R0 (1.00 = clean air). It is a
relative indicator, not a calibrated ppm value. `mics` is `warmup`, `baseline`, `ok` or `none`.

### Handling a public broker that can drop out

The public HiveMQ broker has no uptime guarantee, so the design assumes it can fail:

1. **The device reconnects by itself.** If WiFi or MQTT drops, it retries every 30 s in the
   background while the alarms keep running.
2. **The app shows something straight away.** Messages are retained, so a new visitor gets the
   last reading without waiting. It is labelled "last stored reading" until live data arrives.
3. **Old data is never shown as current.** The app shows the time since the last update. If no
   data arrives for 45 s, or the broker reports the box `offline`, the values are greyed out
   and a warning appears.

## Web app / PWA

![Web app: safe, warning, emergency, dark mode](images/web_app_states.png)

`docs/` is a plain HTML/CSS/JS site served by GitHub Pages (no build step).

The page answers one question: **is the home safe right now?**

- **Safe** (green): no alarms.
- **Warning** (amber): the room is cold or the air is poor.
- **Emergency** (red): the gas sensor has triggered, or nobody has moved for 3 hours.
- **No signal** (grey): the box has gone quiet for 45 s or reported itself offline, so the
  readings are greyed out rather than shown as current.

Below it are four tiles (gas, temperature, air, activity), each with its reading.
*Turn on alerts* gives a phone or desktop notification when a new alarm starts or the box goes
offline. This only works while the page or installed app is open (there is no server to send
background push). On an iPhone it only works after *Add to Home Screen* (iOS 16.4 or later).
It uses [MQTT.js](https://github.com/mqttjs/MQTT.js) 5.17 (bundled as `docs/mqtt.min.js`)
over `wss://broker.hivemq.com:8884/mqtt`. A service worker makes it installable:
on Android or desktop Chrome/Edge use the install icon in the address bar; on an iPhone use
Safari → Share → *Add to Home Screen*.

## Hardware

| Part | Notes |
|---|---|
| Arduino MKR WiFi 1010 | LiPo 1200 mAh on the JST battery socket, through an on/off switch |
| Pololu S7V8F5 buck-boost regulator | 3.3 V → 5 V for the PIR and the LEDs; SHDN can go to D6 |
| SGP30 (I²C 0x58) | TVOC / eCO₂, humidity-compensated with the DHT22 |
| Pimoroni MICS6814 breakout (I²C 0x19) | CO / NO₂ / NH₃ metal-oxide sensor, heater switched in standby |
| DHT22, bare 4-pin (D4) | 10 kΩ pull-up between pin 1 (VCC) and pin 2 (DATA). Pin order: VCC, DATA, NC, GND |
| HC-SR501 PIR (D2) | 5 V and GND from breadboard 2's rails |
| Grove Button v1.1 (D3) | Active HIGH, 3.3 V |
| PKM22EPP-40 piezo buzzer (D5) | |
| 4 LEDs + 4 × BS170 MOSFET | Low-side switches on 5 V, 100 Ω per LED, 1 kΩ gate resistors |

Two breadboards: breadboard 1 holds the MKR and the S7V8F5; breadboard 2 holds the LED driver and
powers the PIR from its 5 V rail. Small labels such as `3.3V` or `GND` next to a pin mean
"wire this pin to that rail".

![Full wiring](hardware/wiring/wiring_full.png)

| Sensors | Button and buzzer | LED driver |
|---|---|---|
| ![Sensors](hardware/wiring/wiring_sensors.png) | ![Button and buzzer](hardware/wiring/wiring_button_buzzer.png) | ![LED driver](hardware/wiring/wiring_leds.png) |

### Enclosure

- `hardware/laser_cut`: laser-cut plywood and acrylic sheets (PDF).
- `hardware/3d_print`: STL files for the trays, sensor sled,
  posts, and the paw button with its cradle and sleeve (see its `README.txt`).
- `hardware/model`: the Blender model of the enclosure (10 Dec 2026; the paw button inside is the earlier cradle, the printed v5 parts are in `hardware/3d_print`).

| Paw button v5, inside | From outside |
|---|---|
| ![Paw button inside](images/button_v5_inside.jpg) | ![Paw button outside](images/button_v5_outside.jpg) |

## Getting started

1. Open `firmware/main_firmware/main_firmware.ino` in the Arduino IDE (board:
   *Arduino MKR WiFi 1010*, from the *Arduino SAMD Boards* package).
   All libraries are bundled in `src/`, so there is nothing else to install.
2. Copy `arduino_secrets.h.example` to `arduino_secrets.h` and put in your WiFi name and
   password. This file is in `.gitignore` and never goes to GitHub.
3. Check `config.h`:
   - `DEMO_MODE 1` uses easy desk thresholds (25 °C, a breath on the SGP30);
     `0` uses the real thresholds.
   - It also holds the calibration constants and the MQTT topic.
4. Optional: run `firmware/test_sketches/t09_mqtt` first. It sends fake readings, so you can check
   WiFi, the broker and the web page before the sensors are involved.
5. Upload, then open the Serial Monitor at 115200 to see the WiFi and MQTT messages and every
   published JSON.
6. Open the web app. The MICS6814 needs about 3 minutes of heater warm-up before the gas value
   appears.

## Calibration

`firmware/test_sketches/t08_calibration` prints a block to paste into `config.h`:

- **DHT22.** Type the reading of a reference thermometer/hygrometer (`t 21.5`, `h 48`) and the
  sketch works out the offset. Without a reference the offset stays 0, so the DHT22's factory
  calibration (±0.5 °C, ±2–5 %RH) applies.
- **MICS6814 R0.** The sketch warms the heater for 10 min, then averages the resistance in clean
  air for 5 min. If `MICS_R0_RED` stays 0, the firmware instead measures R0 for 60 s at every
  start-up, which assumes the box is switched on in clean air.
- **SGP30 baseline.** The SGP30 needs about 12 h of continuous running to learn its baseline.
  Leave the sketch on overnight, then copy the last block (`SGP_BASE_VALID 1`).
  The very large TVOC values seen during early testing (tens of thousands of ppb) came from an
  uncalibrated sensor next to strong sources; they settle once a baseline is set.

## Repository structure

```
firmware/                Arduino code (firmware = the program that runs on the board)
  main_firmware/         final firmware (config.h, arduino_secrets.h.example, src/ libraries)
  test_sketches/         t01–t06 single parts, t07 full system, t08 calibration, t09 WiFi + MQTT
docs/                    web app / PWA (GitHub Pages)
hardware/
  wiring/                wiring diagrams (full system, sensors, button + buzzer, LED driver)
  laser_cut/  3d_print/  model/
images/                  photos (images/photos) and screenshots
media/                   demo videos
```

## Limitations and future work

### Calibration environment
The calibration run (15 Dec 2026, 157 min) was done in a ventilated room with
**four 3D printers running**. Printers give off VOCs and ultrafine particles, so the
"clean air" was not really clean:

- The MICS6814 RED R0 and the SGP30 baseline were learned with that background present.
  If R0 is too low, the gas ratio reads high in truly clean air, which makes the alarm
  slightly *less* sensitive. Re-running `t08_calibration` with the printers off would be better.
- The SGP30 only ran 2.6 h, against the 12 h its datasheet asks for, so its baseline is
  recorded in `config.h` but not used (`SGP_BASE_VALID 0`).
- DHT22 check: it read 23.4 °C against 23 °C from an infrared thermometer pointed at a sheet of
  paper hanging in the room, which is within its ±0.5 °C spec, so no offset was applied. It still
  needs re-checking inside the closed box, because the MICS6814 heater may warm it.

### NO₂ (OX) and NH₃ channels: measured, then dropped
The MICS6814 has two more channels besides RED (CO):

| Channel | Gas | Why it could matter at home |
|---|---|---|
| OX | NO₂, from gas hobs, boilers and traffic | Gas cooking is a major indoor NO₂ source; it irritates the airways and worsens asthma and COPD, which are common in older people |
| NH₃ | Ammonia, from cleaning products, urine and pets | Weak link to safety; could hint at hygiene problems, but that is privacy-sensitive |

They were removed from the firmware because they were the least stable readings during calibration:

| Channel | R0 at 15 min | Reading at 95 min | Reading at 157 min | Change |
|---|---|---|---|---|
| RED (kept) | 231.7 kΩ | ~235 kΩ | ~239 kΩ | about +3 % |
| OX | 11.0 kΩ | ~19 kΩ | ~21.9 kΩ | about +99 % |
| NH₃ | 66.4 kΩ | ~85 kΩ | ~96.5 kΩ | about +45 % |

Possible reasons (not separated in this project):
1. **Warm-up:** metal-oxide sensors can take many hours, up to a day or two when new, to settle;
   the OX and NH₃ elements were clearly still drifting.
2. **Environment:** the open window (traffic NO₂, changing temperature and humidity) and the
   3D printers' emissions changed the background during the run.
3. **Cross-sensitivity:** each channel reacts to many gases, not just its namesake, so a change
   cannot be pinned on NO₂ or ammonia.
4. **No ppm calibration:** the ratios are relative only; turning them into concentrations needs a
   reference instrument.

**Future work:** a "kitchen ventilation" alert based on the OX channel (NO₂ rises together with CO
when a gas hob runs in a poorly ventilated room), after a longer burn-in (24–48 h) and a
calibration in genuinely clean air, ideally checked against a reference NO₂ sensor.

### Other limits
- The MICS6814 gives relative gas ratios, not certified CO ppm. **It is not a replacement for a
  certified CO alarm** (BS EN 50291). It is an extra early warning.
- The public broker is unauthenticated: anyone who knows the topic can read (or fake) the data.
  A real deployment should use a private broker with credentials and TLS on the device.
- The web page only updates while it is open; background push alerts would need a server
  (e.g. Web Push).
- The no-movement alarm uses a fixed 3 hours, day and night, so it can go off while the person sleeps.
  A next step would be quiet hours at night. (`DEMO_MODE 1` shortens it to 1 minute for a demo.)

## Credits

The bundled libraries keep their original licences: Adafruit SGP30, Adafruit BusIO and
Adafruit DHT (BSD/MIT), Pimoroni IOExpander, PubSubClient by Nick O'Leary (MIT),
Arduino WiFiNINA (LGPL), and MQTT.js (MIT).
