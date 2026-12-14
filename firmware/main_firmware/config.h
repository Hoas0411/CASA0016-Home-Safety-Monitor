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
#else
  #define COLD_C      18.0   // UK guidance: keep rooms of older people at 18 degC or above
  #define TVOC_LIMIT  660    // ppb, "poor" band of common IAQ tables
  #define ECO2_LIMIT  1500   // ppm, ventilation needed
  #define CO_RATIO    0.60   // Rs/R0 drop for CO / combustion gases
#endif

// ---------- calibration (paste the block printed by tests/calib1_sensors) ----------
#define TEMP_OFFSET_C   0.00   // no reference thermometer -> DHT22 factory calibration
#define HUM_OFFSET_PCT  0.0
#define MICS_R0_RED     0      // ohm. 0 = measure R0 at every start-up (clean air needed)
#define SGP_BASE_ECO2   0x0000
#define SGP_BASE_TVOC   0x0000
#define SGP_BASE_VALID  0      // 1 only after >= 12 h calibration run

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
