/*
  calib1_sensors - CASA0016 calibration sketch
  ------------------------------------------------
  Measures the constants the final firmware needs and prints them as a
  ready-to-paste config.h block.

    1. DHT22   : temperature / humidity offset against a reference thermometer
                 (optional - type "t 21.5" and/or "h 48" in the Serial Monitor).
    2. MICS6814: R0 of the RED (CO), OX (NO2) and NH3 channels in clean air,
                 after a 10 minute heater warm-up, averaged over 5 minutes.
    3. SGP30   : IAQ baseline. Valid only after >= 12 h of running, so leave
                 this sketch running overnight and copy the LAST block printed.

  How to use
    - Air the room for ~5 min first (window open), then close it.
      No cooking, candles, perfume or alcohol wipes nearby.
    - Put the device where it will live (inside its box if possible).
    - Serial Monitor at 115200, line ending "Newline".
    - Commands:  t <degC>   reference temperature, e.g.  t 21.5
                 h <%RH>    reference humidity,    e.g.  h 48
                 p          print the config.h block now

  Wiring: same as test12 (DHT22 D4, SGP30 0x58 + MICS6814 0x19 on I2C).
*/
#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"
#include "src/DHT.h"
#include "src/IOExpander.h"

const int DHT_PIN = 4;
const uint8_t MICS_VREF = 14, MICS_RED = 13, MICS_NH3 = 11, MICS_OX = 12, MICS_HEATER_EN = 1;

const unsigned long WARMUP_S  = 600;    // 10 min heater warm-up
const unsigned long R0_S      = 300;    // 5 min averaging
const unsigned long SGP_VALID_S = 12UL * 3600UL;
const unsigned long PRINT_EVERY_S = 600; // config block every 10 min

Adafruit_SGP30 sgp;
DHT dht(DHT_PIN, DHT22);
IOExpander ioe(Wire, 0x19);
bool okSGP = false, okMICS = false;

// DHT averages (running mean over the last ~5 min, exponential)
float tAvg = NAN, hAvg = NAN;
float refT = NAN, refH = NAN;

// MICS
enum { WARMING, AVERAGING, DONE } micsState = WARMING;
double sumRed = 0, sumOx = 0, sumNh3 = 0; unsigned long nR0 = 0;
float r0Red = 0, r0Ox = 0, r0Nh3 = 0;

// SGP30
uint16_t baseECO2 = 0, baseTVOC = 0;
int tvoc = 0, eco2 = 0;

unsigned long t0;
String line;

float toOhms(float v, float vref) { return (vref - v <= 0.001) ? 0 : v * 56000.0 / (vref - v); }

uint32_t absHumidity(float t, float rh) {          // mg/m^3 for SGP30 compensation
  float ah = 216.7f * ((rh / 100.0f) * 6.112f * exp((17.62f * t) / (243.12f + t)) / (273.15f + t));
  return (uint32_t)(1000.0f * ah);
}

unsigned long secs() { return (millis() - t0) / 1000UL; }

void printConfig() {
  float tOff = (!isnan(refT) && !isnan(tAvg)) ? refT - tAvg : 0.0;
  float hOff = (!isnan(refH) && !isnan(hAvg)) ? refH - hAvg : 0.0;
  bool sgpValid = secs() >= SGP_VALID_S;

  Serial.println();
  Serial.println(F("// ===== paste into config.h ====="));
  Serial.print(F("// measured after ")); Serial.print(secs() / 60); Serial.println(F(" min"));
  Serial.print(F("#define TEMP_OFFSET_C   ")); Serial.print(tOff, 2);
  Serial.println(isnan(refT) ? F("   // no reference given -> 0") : F(""));
  Serial.print(F("#define HUM_OFFSET_PCT  ")); Serial.print(hOff, 1);
  Serial.println(isnan(refH) ? F("   // no reference given -> 0") : F(""));
  if (micsState == DONE) {
    Serial.print(F("#define MICS_R0_RED     ")); Serial.print(r0Red, 0); Serial.println(F("  // ohm, clean air"));
    Serial.print(F("#define MICS_R0_OX      ")); Serial.print(r0Ox, 0);  Serial.println(F("  // ohm"));
    Serial.print(F("#define MICS_R0_NH3     ")); Serial.print(r0Nh3, 0); Serial.println(F("  // ohm"));
  } else {
    Serial.println(F("// MICS R0 not ready yet (needs 15 min)"));
  }
  if (okSGP && sgp.getIAQBaseline(&baseECO2, &baseTVOC)) {
    Serial.print(F("#define SGP_BASE_ECO2   0x")); Serial.println(baseECO2, HEX);
    Serial.print(F("#define SGP_BASE_TVOC   0x")); Serial.println(baseTVOC, HEX);
    Serial.print(F("#define SGP_BASE_VALID  ")); Serial.print(sgpValid ? 1 : 0);
    Serial.println(sgpValid ? F("  // >= 12 h, OK to use") : F("  // < 12 h, keep running - do NOT use yet"));
  }
  Serial.println(F("// ================================"));
  Serial.println();
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') { line += c; continue; }
    line.trim();
    if (line.startsWith("t ")) { refT = line.substring(2).toFloat(); Serial.print(F(">> reference T = ")); Serial.println(refT, 1); }
    else if (line.startsWith("h ")) { refH = line.substring(2).toFloat(); Serial.print(F(">> reference RH = ")); Serial.println(refH, 1); }
    else if (line == "p") printConfig();
    line = "";
  }
}

void setup() {
  Serial.begin(115200);
  unsigned long w = millis(); while (!Serial && millis() - w < 5000) {}
  Wire.begin();
  dht.begin();
  okSGP = sgp.begin();
  okMICS = ioe.initialise();
  if (okMICS) {
    ioe.setMode(MICS_VREF, IOExpander::PIN_ADC); ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
    ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);  ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
    ioe.setMode(MICS_HEATER_EN, IOExpander::PIN_OUT);
    ioe.output(MICS_HEATER_EN, LOW);               // heater ON
  }
  Serial.println(F("=== CASA0016 calibration ==="));
  Serial.print(F("SGP30: ")); Serial.println(okSGP ? F("OK") : F("NOT FOUND"));
  Serial.print(F("MICS6814: ")); Serial.println(okMICS ? F("OK") : F("NOT FOUND"));
  Serial.println(F("Keep the air clean. MICS warm-up 10 min, then 5 min R0 averaging."));
  Serial.println(F("Optional: type  t 21.5  /  h 48  with your thermometer's reading."));
  t0 = millis();
}

void loop() {
  static unsigned long lastSgp = 0, lastDht = 0, lastLog = 0, lastCfg = 0;
  unsigned long now = millis();
  handleSerial();

  // DHT22 every 2.5 s, exponential mean (~5 min)
  if (now - lastDht >= 2500) {
    lastDht = now;
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) {
      const float a = 0.02;
      tAvg = isnan(tAvg) ? t : tAvg + a * (t - tAvg);
      hAvg = isnan(hAvg) ? h : hAvg + a * (h - hAvg);
    }
  }

  // SGP30 must be read every 1 s for its baseline algorithm
  if (okSGP && now - lastSgp >= 1000) {
    lastSgp = now;
    if (!isnan(tAvg)) sgp.setHumidity(absHumidity(tAvg, hAvg));
    if (sgp.IAQmeasure()) { tvoc = sgp.TVOC; eco2 = sgp.eCO2; }
  }

  // MICS
  float vref = 0, rRed = 0, rOx = 0, rNh3 = 0;
  if (okMICS) {
    vref = ioe.getAdcVref();
    rRed = toOhms(ioe.inputAsVoltage(MICS_RED), vref);
    rOx  = toOhms(ioe.inputAsVoltage(MICS_OX), vref);
    rNh3 = toOhms(ioe.inputAsVoltage(MICS_NH3), vref);
    unsigned long s = secs();
    if (micsState == WARMING && s >= WARMUP_S) {
      micsState = AVERAGING;
      Serial.println(F(">> MICS warm-up done, averaging R0 for 5 min..."));
    } else if (micsState == AVERAGING) {
      sumRed += rRed; sumOx += rOx; sumNh3 += rNh3; nR0++;
      if (s >= WARMUP_S + R0_S && nR0) {
        r0Red = sumRed / nR0; r0Ox = sumOx / nR0; r0Nh3 = sumNh3 / nR0;
        micsState = DONE;
        Serial.println(F(">> MICS R0 done"));
        printConfig();
      }
    }
  }

  // log line every 10 s
  if (now - lastLog >= 10000) {
    lastLog = now;
    unsigned long s = secs();
    Serial.print(s / 60); Serial.print(':'); if (s % 60 < 10) Serial.print('0'); Serial.print(s % 60);
    Serial.print(F("  T ")); if (isnan(tAvg)) Serial.print(F("--")); else Serial.print(tAvg, 2);
    Serial.print(F("  RH ")); if (isnan(hAvg)) Serial.print(F("--")); else Serial.print(hAvg, 1);
    Serial.print(F("  TVOC ")); Serial.print(tvoc); Serial.print(F("  eCO2 ")); Serial.print(eco2);
    if (okMICS) {
      Serial.print(F("  Rred ")); Serial.print(rRed / 1000.0, 1);
      Serial.print(F("k Rox ")); Serial.print(rOx / 1000.0, 1);
      Serial.print(F("k Rnh3 ")); Serial.print(rNh3 / 1000.0, 1); Serial.print('k');
      if (micsState == WARMING) { Serial.print(F("  warm-up ")); Serial.print((long)WARMUP_S - (long)s); Serial.print('s'); }
      else if (micsState == AVERAGING) Serial.print(F("  averaging R0"));
    }
    Serial.println();
  }

  if (now - lastCfg >= PRINT_EVERY_S * 1000UL) { lastCfg = now; if (secs() > 60) printConfig(); }
  delay(200);
}
