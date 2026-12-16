// config.h - settings for the CASA0016 home safety monitor
// Thresholds, calibration constants and MQTT settings live here so the
// main sketch never needs editing. WiFi passwords go in arduino_secrets.h.
#pragma once

// ---------- mode ----------
// 1 = desk demo: thresholds that are easy to trigger with a breath / warm fingers.
// 0 = real use in a home.
#define DEMO_MODE 0

#if DEMO_MODE
  #define COLD_C      25.0   // degC
  #define TVOC_LIMIT  200    // ppb
  #define ECO2_LIMIT  1000   // ppm
  #define CO_RATIO    0.80   // MICS RED Rs/R0 (lower = more reducing gas)
  #define INACTIVE_S  60     // no movement for 1 min -> alarm (easy to show in class)
#else
  #define COLD_C      20.0   // UK guidance: keep living rooms of older people at 18 degC or above, but i think for old people especially 20 degC is quite low
  #define TVOC_LIMIT  660    // ppb, "poor" band of common IAQ tables
  #define ECO2_LIMIT  1500   // ppm, ventilation needed
  #define CO_RATIO    0.60   // Rs/R0 drop for CO / combustion gases
  #define INACTIVE_S  10800  // no movement for 3 h -> alarm (the person may have fallen)
#endif

// ---------- calibration (from test_sketches/t08_calibration, 154 min run, 15 Dec 2026) ----------
#define TEMP_OFFSET_C   0.00   // no reference thermometer, so trusting the DHT22's factory calibration
#define HUM_OFFSET_PCT  0.0
#define MICS_R0_RED     231652 // ohm in clean air - this is the one the gas alarm uses
// SGP30 only ran ~2.5 h, the datasheet wants 12 h before you save a baseline,
// so I'm not using it yet - the sensor just learns its own baseline after each start-up.
#define SGP_BASE_ECO2   0x95DD
#define SGP_BASE_TVOC   0xA435
#define SGP_BASE_VALID  0

// ---------- timing ----------
#define MICS_WARMUP_S     180  // heater warm-up after power-on
#define MICS_BASELINE_S   60   // only used when MICS_R0_RED == 0
#define ACTIVITY_HOLD_S   10   // green LED stays on after motion
#define ALARM_REPEAT_MS   30000
#define POWER_HOLD_MS     3000

// ---------- MQTT ----------
#define MQTT_HOST         "broker.hivemq.com"   // public broker, no login
#define MQTT_PORT         1883
#define MQTT_TOPIC_BASE   "casa0016/hoas0411/home-safety"   // .../data and .../status
#define PUBLISH_EVERY_MS  10000
#define NET_RETRY_MS      30000                 // wait between reconnect attempts
