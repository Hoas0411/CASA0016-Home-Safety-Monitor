/*
  Test 10 - full system test (everything except the PIR and the 4 LEDs)

  Parts and pins (full_wiring_v7):
    Grove button  SIG -> D3   (VCC 3.3 V, board has its own pull-down: pressed = HIGH)
    DHT22 (bare)  DATA -> D4  (pin 1 VCC 3.3 V, pin 4 GND, 10k between pin 1 and pin 2)
    Buzzer        D5 and GND  (PKM22EPP-40, loudest at ~4 kHz)
    SGP30         I2C 0x58    (VIN 3.3 V)  SDA D11, SCL D12
    MICS6814      I2C 0x19    (Pimoroni breakout, 3-5V pin on 3.3 V)  SDA D11, SCL D12

  Libraries: bundled in the src/ folder next to this file (Adafruit SGP30 2.0.3, Adafruit BusIO 1.17.4,
    DHT sensor library 1.4.7, IOExpander Library 1.0.0). Keep the src folder together with the .ino.

  Serial Monitor: 115200 baud.

  What it does:
    1. Start-up self-check: I2C scan, then PASS / FAIL for every part, 2 beeps if all is OK.
    2. Every 2 s one status line: button, temperature, humidity, TVOC, eCO2, MICS RED / OX / NH3
       and the RED ratio Rs/R0 (the CO channel).
    3. MICS6814: heater on at start, WARMUP_S seconds warm-up, then BASELINE_S seconds of clean air
       to measure R0. After that "CO?" alarm when RED ratio < CO_RATIO (one beep).
    4. Button: short press = beep + message.  Hold 2 s = take a new MICS baseline (clean air!).
    5. Commands: h help   s self-check   b new MICS baseline   z buzzer test
*/

#include <Wire.h>
#include <SPI.h>                  // needed by the bundled Adafruit BusIO code
// The libraries are bundled in this sketch's src/ folder, so nothing has to be installed:
#include "src/Adafruit_SGP30.h"
#include "src/DHT.h"
#include "src/IOExpander.h"

// ---------- pins ----------
const int BUTTON = 3;
const int DHT_PIN = 4;
const int BUZZER = 5;

// ---------- settings ----------
const unsigned long WARMUP_S   = 180;   // MICS warm-up before the baseline (real device: 10 min = 600)
const unsigned long BASELINE_S = 60;    // clean-air averaging time for R0
const float CO_RATIO   = 0.60;          // RED Rs/R0 below this -> "CO / reducing gas" alarm
const int   TVOC_LIMIT = 660;           // ppb, same as the main project
const float COLD_C     = 18.0;          // UK indoor guidance
const unsigned long HOLD_MS = 2000;     // long press = new baseline

// ---------- MICS6814 (Pimoroni) pins on its IO expander ----------
const uint8_t MICS_VREF = 14, MICS_RED = 13, MICS_NH3 = 11, MICS_OX = 12, MICS_HEATER_EN = 1;

Adafruit_SGP30 sgp;
DHT dht(DHT_PIN, DHT22);
IOExpander ioe(Wire, 0x19);

bool okSGP = false, okMICS = false, okDHT = false;

// sensor values
float tempC = NAN, hum = NAN;
uint16_t tvoc = 0, eco2 = 0;
float rRed = 0, rOx = 0, rNh3 = 0;

// MICS state
enum MicsState { WARMING, BASELINE, RUNNING };
MicsState micsState = WARMING;
unsigned long micsT0 = 0;
float r0Sum = 0; unsigned long r0N = 0; float r0 = 0;
bool coAlarm = false;

// button state
int btnStable = LOW, btnLast = LOW;
unsigned long btnChange = 0, btnDownAt = 0;
bool longDone = false;
unsigned long presses = 0;

// timers
unsigned long tSgp = 0, tDht = 0, tMics = 0, tPrint = 0;

// ---------------------------------------------------------------
void beep(int n, int ms = 120) {
  for (int i = 0; i < n; i++) { tone(BUZZER, 4000); delay(ms); noTone(BUZZER); delay(ms); }
}

float toOhms(float v, float vref) {
  if (vref - v <= 0.001) return 0;
  return v * 56000.0 / (vref - v);      // 56k load resistor on the breakout
}

// absolute humidity [mg/m^3] for SGP30 compensation (from the Adafruit example)
uint32_t absHumidity(float t, float rh) {
  const float a = 216.7f * ((rh / 100.0f) * 6.112f * exp((17.62f * t) / (243.12f + t)) / (273.15f + t));
  return (uint32_t)(1000.0f * a);
}

bool i2cPresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void startMicsBaseline() {
  micsState = BASELINE; micsT0 = millis(); r0Sum = 0; r0N = 0; coAlarm = false;
  Serial.println(F(">> MICS: measuring a new baseline for 60 s - keep the air clean (no breath, no alcohol)"));
}

void printHelp() {
  Serial.println(F("Commands: h help | s self-check | b new MICS baseline | z buzzer test"));
  Serial.println(F("Button: short press = beep, hold 2 s = new MICS baseline"));
}

void selfCheck() {
  Serial.println();
  Serial.println(F("========== SELF-CHECK =========="));
  Serial.print(F("I2C scan:"));
  int found = 0;
  for (byte a = 1; a < 127; a++) if (i2cPresent(a)) { Serial.print(F(" 0x")); if (a < 16) Serial.print('0'); Serial.print(a, HEX); found++; }
  if (!found) Serial.print(F(" nothing - check SDA (D11) / SCL (D12) / 3.3 V / GND"));
  Serial.println();
  Serial.print(F("SGP30    (0x58) : ")); Serial.println(okSGP ? F("PASS") : F("FAIL - not found"));
  Serial.print(F("MICS6814 (0x19) : ")); Serial.println(okMICS ? F("PASS") : F("FAIL - not found (if the scan shows 0x18, change 0x19 to 0x18)"));
  float t = dht.readTemperature();
  okDHT = !isnan(t);
  Serial.print(F("DHT22    (D4)   : ")); Serial.println(okDHT ? F("PASS") : F("FAIL - check DATA on D4, 10k pull-up, VCC/GND"));
  Serial.print(F("Button   (D3)   : now ")); Serial.print(digitalRead(BUTTON) ? F("HIGH (pressed?)") : F("LOW (released) - OK"));
  Serial.println(F("  -> press it to test"));
  Serial.println(F("Buzzer   (D5)   : you should hear 2 short beeps now"));
  beep(2);
  Serial.println(F("PIR + LEDs      : not connected yet, skipped"));
  Serial.println(F("================================"));
}

// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 4000) {}
  pinMode(BUTTON, INPUT);
  pinMode(BUZZER, OUTPUT);
  Wire.begin();
  dht.begin();

  Serial.println(F("\n=== Test 10: full system (no PIR, no LEDs) ==="));
  okSGP = sgp.begin();
  if (okSGP) Serial.println(F("SGP30 started (first ~15 s it always reads 400 ppm / 0 ppb)"));

  okMICS = ioe.initialise();
  if (okMICS) {
    ioe.setMode(MICS_VREF, IOExpander::PIN_ADC);
    ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
    ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);
    ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
    ioe.setMode(MICS_HEATER_EN, IOExpander::PIN_OUT);
    ioe.output(MICS_HEATER_EN, LOW);     // heater on
    micsT0 = millis();
    Serial.print(F("MICS6814 heater on, warm-up ")); Serial.print(WARMUP_S); Serial.println(F(" s"));
  }
  delay(2000);                           // DHT22 needs 2 s after power-up
  selfCheck();
  printHelp();
}

// ---------------------------------------------------------------
void loop() {
  unsigned long now = millis();

  // ---- commands ----
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'h') printHelp();
    else if (c == 's') selfCheck();
    else if (c == 'b' && okMICS) startMicsBaseline();
    else if (c == 'z') { Serial.println(F("Buzzer: 4 kHz x 3")); beep(3, 200); }
  }

  // ---- button (debounced, pressed = HIGH) ----
  int r = digitalRead(BUTTON);
  if (r != btnLast) { btnChange = now; btnLast = r; }
  if (now - btnChange > 30 && r != btnStable) {
    btnStable = r;
    if (btnStable == HIGH) {
      presses++; btnDownAt = now; longDone = false;
      Serial.print(F(">> BUTTON pressed #")); Serial.println(presses);
      tone(BUZZER, 4000, 80);
    } else {
      Serial.print(F(">> BUTTON released after ")); Serial.print(now - btnDownAt); Serial.println(F(" ms"));
    }
  }
  if (btnStable == HIGH && !longDone && now - btnDownAt > HOLD_MS) {
    longDone = true;
    if (okMICS) { beep(2, 60); startMicsBaseline(); }
  }

  // ---- SGP30: must be read once per second ----
  if (okSGP && now - tSgp >= 1000) {
    tSgp = now;
    if (!isnan(tempC) && !isnan(hum)) sgp.setHumidity(absHumidity(tempC, hum));
    if (sgp.IAQmeasure()) { tvoc = sgp.TVOC; eco2 = sgp.eCO2; }
  }

  // ---- DHT22: every 2.5 s ----
  if (now - tDht >= 2500) {
    tDht = now;
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) { tempC = t; hum = h; okDHT = true; } else okDHT = false;
  }

  // ---- MICS6814: every 1 s ----
  if (okMICS && now - tMics >= 1000) {
    tMics = now;
    float vref = ioe.getAdcVref();
    rRed = toOhms(ioe.inputAsVoltage(MICS_RED), vref);
    rOx  = toOhms(ioe.inputAsVoltage(MICS_OX), vref);
    rNh3 = toOhms(ioe.inputAsVoltage(MICS_NH3), vref);
    if (micsState == WARMING && now - micsT0 >= WARMUP_S * 1000UL) startMicsBaseline();
    else if (micsState == BASELINE) {
      r0Sum += rRed; r0N++;
      if (now - micsT0 >= BASELINE_S * 1000UL && r0N > 0) {
        r0 = r0Sum / r0N; micsState = RUNNING;
        Serial.print(F(">> MICS baseline R0 = ")); Serial.print(r0 / 1000.0, 1); Serial.println(F(" kOhm. Ready for the CO test."));
        beep(1);
      }
    } else if (micsState == RUNNING && r0 > 0) {
      bool nowAlarm = (rRed / r0) < CO_RATIO;
      if (nowAlarm && !coAlarm) { Serial.println(F(">> CO / REDUCING GAS ALARM")); beep(3, 100); }
      if (!nowAlarm && coAlarm) Serial.println(F(">> gas back to normal"));
      coAlarm = nowAlarm;
    }
  }

  // ---- status line every 2 s ----
  if (now - tPrint >= 2000) {
    tPrint = now;
    Serial.print(F("BTN ")); Serial.print(btnStable ? F("ON ") : F("off"));
    Serial.print(F(" | T ")); if (isnan(tempC)) Serial.print(F("--")); else Serial.print(tempC, 1);
    Serial.print(F(" C  RH ")); if (isnan(hum)) Serial.print(F("--")); else Serial.print(hum, 0);
    Serial.print(F(" %"));
    if (!isnan(tempC) && tempC < COLD_C) Serial.print(F(" COLD"));
    Serial.print(F(" | TVOC ")); Serial.print(tvoc); Serial.print(F(" ppb  eCO2 ")); Serial.print(eco2); Serial.print(F(" ppm"));
    if (tvoc > TVOC_LIMIT) Serial.print(F(" POOR-AIR"));
    if (okMICS) {
      Serial.print(F(" | RED ")); Serial.print(rRed / 1000.0, 1);
      Serial.print(F("k OX ")); Serial.print(rOx / 1000.0, 1);
      Serial.print(F("k NH3 ")); Serial.print(rNh3 / 1000.0, 1); Serial.print('k');
      if (micsState == WARMING) { Serial.print(F(" | warm-up ")); Serial.print(WARMUP_S - (now - micsT0) / 1000); Serial.print(F(" s")); }
      else if (micsState == BASELINE) Serial.print(F(" | baseline..."));
      else { Serial.print(F(" | RED ratio ")); Serial.print(rRed / r0, 2); if (coAlarm) Serial.print(F(" CO?")); }
    } else Serial.print(F(" | MICS missing"));
    Serial.println();
  }
}
