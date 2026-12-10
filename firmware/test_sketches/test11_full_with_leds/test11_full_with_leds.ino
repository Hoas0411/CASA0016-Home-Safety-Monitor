/*
  Test 11 - complete system test: every sensor drives its LED

  Wiring (full_wiring_v7, LEDs all on 5 V through 100R + BS170):
    PIR HC-SR501  OUT -> D2     (VCC 5 V, GND)        -> green  "Activity" LED  D9
    Grove button  SIG -> D3     (VCC 3.3 V)           -> acknowledge / LED test / new baseline
    DHT22         DATA -> D4    (3.3 V, 10k pull-up)  -> yellow "Cold" LED      D8
    Buzzer        D5 / GND
    SGP30         I2C 0x58                            -> blue   "Air" LED       D7
    MICS6814      I2C 0x19  (RED channel = CO)        -> red    "Gas" LED       D10

  Libraries are bundled in the src/ folder (keep it next to this .ino). Serial Monitor 115200.

  LED rules
    red    Gas      MICS RED ratio Rs/R0 < CO_RATIO         (off again above CO_RATIO + 0.10)
    green  Activity PIR saw motion in the last ACTIVITY_HOLD_S seconds
    yellow Cold     temperature < COLD_C                    (off again above COLD_C + 0.5)
    blue   Air      TVOC > TVOC_LIMIT or eCO2 > ECO2_LIMIT  (off again below 80 % of the limits)
  Buzzer: 3 beeps when an alarm (gas / cold / air) starts, repeated every 30 s until it clears
          or you press the button.

  TEST MODE (on by default): easier thresholds so you can trigger everything at your desk
    cold 25 C (warm the DHT22 with your fingers -> LED off, let go -> on), TVOC 200 ppb,
    CO ratio 0.80, MICS warm-up 3 min.  Send 'm' to switch to the real values
    (18 C, 660 ppb, 0.60, 10 min warm-up).

  Button: short press = silence the buzzer + flash all 4 LEDs once
          hold 2 s     = new MICS baseline (do it in clean air)
  Commands: h help | t LED test | m test/real mode | b new MICS baseline | s status | z buzzer
*/

#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"
#include "src/DHT.h"
#include "src/IOExpander.h"

// ---------- pins ----------
const int PIR_PIN = 2, BUTTON = 3, DHT_PIN = 4, BUZZER = 5;
const int LED_GAS = 10, LED_ACT = 9, LED_COLD = 8, LED_AIR = 7;
// brightness (all LEDs on 5 V / 100R): red and yellow ~30 mA at 255, so cap them
const int MAX_GAS = 150, MAX_ACT = 255, MAX_COLD = 150, MAX_AIR = 255;

// ---------- thresholds ----------
bool testMode = true;
float COLD_C;  int TVOC_LIMIT;  int ECO2_LIMIT;  float CO_RATIO;  unsigned long WARMUP_S;
const unsigned long BASELINE_S = 60, ACTIVITY_HOLD_S = 10, REPEAT_MS = 30000, HOLD_MS = 2000;
void applyMode() {
  if (testMode) { COLD_C = 25.0; TVOC_LIMIT = 200; ECO2_LIMIT = 1000; CO_RATIO = 0.80; WARMUP_S = 180; }
  else          { COLD_C = 18.0; TVOC_LIMIT = 660; ECO2_LIMIT = 1500; CO_RATIO = 0.60; WARMUP_S = 600; }
}

// ---------- MICS6814 pins on the Pimoroni IO expander ----------
const uint8_t MICS_VREF = 14, MICS_RED = 13, MICS_NH3 = 11, MICS_OX = 12, MICS_HEATER_EN = 1;

Adafruit_SGP30 sgp;
DHT dht(DHT_PIN, DHT22);
IOExpander ioe(Wire, 0x19);
bool okSGP = false, okMICS = false, okDHT = false;

float tempC = NAN, hum = NAN;
uint16_t tvoc = 0, eco2 = 0;
float rRed = 0, rOx = 0, rNh3 = 0, r0 = 0, r0Sum = 0;
unsigned long r0N = 0;
enum MicsState { WARMING, BASELINE, RUNNING } micsState = WARMING;
unsigned long micsT0 = 0;

bool gasOn = false, coldOn = false, airOn = false, actOn = false;
unsigned long lastMotion = 0, lastAlarmBeep = 0;
bool silenced = false;
int pirLast = LOW;

int btnStable = LOW, btnLast = LOW;
unsigned long btnChange = 0, btnDownAt = 0;
bool longDone = false;

unsigned long tSgp = 0, tDht = 0, tMics = 0, tPrint = 0;

// ---------------------------------------------------------------
void led(int pin, int maxv, bool on) { analogWrite(pin, on ? maxv : 0); }   // always analogWrite on the SAMD
void beep(int n, int ms = 120) { for (int i = 0; i < n; i++) { tone(BUZZER, 4000); delay(ms); noTone(BUZZER); delay(ms); } }

void showLeds() {
  led(LED_GAS, MAX_GAS, gasOn);
  led(LED_ACT, MAX_ACT, actOn);
  led(LED_COLD, MAX_COLD, coldOn);
  led(LED_AIR, MAX_AIR, airOn);
}

void ledTest() {
  const int pins[4] = {LED_GAS, LED_ACT, LED_COLD, LED_AIR};
  const int maxs[4] = {MAX_GAS, MAX_ACT, MAX_COLD, MAX_AIR};
  const char* names[4] = {"red   Gas      D10", "green Activity D9", "yellow Cold    D8", "blue  Air      D7"};
  Serial.println(F("LED test: each LED on for 1 s"));
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 4; j++) analogWrite(pins[j], 0);
    analogWrite(pins[i], maxs[i]);
    Serial.print(F("  ")); Serial.println(names[i]);
    delay(1000);
  }
  for (int j = 0; j < 4; j++) analogWrite(pins[j], 0);
  showLeds();
}

float toOhms(float v, float vref) { return (vref - v <= 0.001) ? 0 : v * 56000.0 / (vref - v); }

uint32_t absHumidity(float t, float rh) {
  const float a = 216.7f * ((rh / 100.0f) * 6.112f * exp((17.62f * t) / (243.12f + t)) / (273.15f + t));
  return (uint32_t)(1000.0f * a);
}

bool i2cPresent(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }

void startBaseline() {
  micsState = BASELINE; micsT0 = millis(); r0Sum = 0; r0N = 0; gasOn = false;
  Serial.println(F(">> MICS: new baseline, 60 s - keep the air clean"));
}

void printMode() {
  Serial.print(testMode ? F("TEST MODE") : F("REAL MODE"));
  Serial.print(F(": cold < ")); Serial.print(COLD_C, 1); Serial.print(F(" C, TVOC > ")); Serial.print(TVOC_LIMIT);
  Serial.print(F(" ppb or eCO2 > ")); Serial.print(ECO2_LIMIT); Serial.print(F(" ppm, CO ratio < ")); Serial.print(CO_RATIO, 2);
  Serial.print(F(", MICS warm-up ")); Serial.print(WARMUP_S); Serial.println(F(" s"));
}

void printHelp() {
  Serial.println(F("Commands: h help | t LED test | m test/real mode | b new MICS baseline | s status | z buzzer"));
  Serial.println(F("Button: short = silence + flash LEDs, hold 2 s = new MICS baseline"));
}

void selfCheck() {
  Serial.println(F("========== SELF-CHECK =========="));
  Serial.print(F("I2C:"));
  for (byte a = 1; a < 127; a++) if (i2cPresent(a)) { Serial.print(F(" 0x")); if (a < 16) Serial.print('0'); Serial.print(a, HEX); }
  Serial.println();
  Serial.print(F("SGP30 0x58  : ")); Serial.println(okSGP ? F("PASS") : F("FAIL"));
  Serial.print(F("MICS  0x19  : ")); Serial.println(okMICS ? F("PASS") : F("FAIL (if the scan shows 0x18 change 0x19 to 0x18)"));
  okDHT = !isnan(dht.readTemperature());
  Serial.print(F("DHT22 D4    : ")); Serial.println(okDHT ? F("PASS") : F("FAIL"));
  Serial.print(F("PIR   D2    : now ")); Serial.println(digitalRead(PIR_PIN) ? F("HIGH (motion)") : F("LOW - wave your hand to test (PIR needs ~60 s after power-up)"));
  Serial.print(F("Button D3   : now ")); Serial.println(digitalRead(BUTTON) ? F("HIGH") : F("LOW - OK"));
  printMode();
  Serial.println(F("================================"));
}

// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 4000) {}
  pinMode(PIR_PIN, INPUT); pinMode(BUTTON, INPUT); pinMode(BUZZER, OUTPUT);
  pinMode(LED_GAS, OUTPUT); pinMode(LED_ACT, OUTPUT); pinMode(LED_COLD, OUTPUT); pinMode(LED_AIR, OUTPUT);
  applyMode();
  Wire.begin();
  dht.begin();

  Serial.println(F("\n=== Test 11: complete system, sensors -> LEDs ==="));
  okSGP = sgp.begin();
  okMICS = ioe.initialise();
  if (okMICS) {
    ioe.setMode(MICS_VREF, IOExpander::PIN_ADC); ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
    ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);  ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
    ioe.setMode(MICS_HEATER_EN, IOExpander::PIN_OUT);
    ioe.output(MICS_HEATER_EN, LOW);           // heater on
    micsT0 = millis();
  }
  delay(2000);
  ledTest();
  selfCheck();
  beep(2);
  printHelp();
}

// ---------------------------------------------------------------
void loop() {
  unsigned long now = millis();

  // ---------- commands ----------
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'h') printHelp();
    else if (c == 't') ledTest();
    else if (c == 's') selfCheck();
    else if (c == 'z') beep(3, 200);
    else if (c == 'b' && okMICS) startBaseline();
    else if (c == 'm') { testMode = !testMode; applyMode(); printMode(); }
  }

  // ---------- button ----------
  int r = digitalRead(BUTTON);
  if (r != btnLast) { btnChange = now; btnLast = r; }
  if (now - btnChange > 30 && r != btnStable) {
    btnStable = r;
    if (btnStable == HIGH) {
      btnDownAt = now; longDone = false;
      silenced = true; noTone(BUZZER);
      Serial.println(F(">> BUTTON: buzzer silenced"));
      for (int i = 0; i < 2; i++) {               // flash all LEDs
        analogWrite(LED_GAS, MAX_GAS); analogWrite(LED_ACT, MAX_ACT); analogWrite(LED_COLD, MAX_COLD); analogWrite(LED_AIR, MAX_AIR);
        delay(120);
        analogWrite(LED_GAS, 0); analogWrite(LED_ACT, 0); analogWrite(LED_COLD, 0); analogWrite(LED_AIR, 0);
        delay(120);
      }
      showLeds();
    }
  }
  if (btnStable == HIGH && !longDone && now - btnDownAt > HOLD_MS) {
    longDone = true;
    if (okMICS) { beep(2, 60); startBaseline(); }
  }

  // ---------- PIR -> green ----------
  int p = digitalRead(PIR_PIN);
  if (p == HIGH) {
    if (pirLast == LOW) Serial.println(F(">> MOTION (PIR)"));
    lastMotion = now;
  }
  pirLast = p;
  actOn = lastMotion != 0 && now - lastMotion < ACTIVITY_HOLD_S * 1000UL;

  // ---------- SGP30 (1 Hz) -> blue ----------
  if (okSGP && now - tSgp >= 1000) {
    tSgp = now;
    if (!isnan(tempC) && !isnan(hum)) sgp.setHumidity(absHumidity(tempC, hum));
    if (sgp.IAQmeasure()) { tvoc = sgp.TVOC; eco2 = sgp.eCO2; }
    if (!airOn && (tvoc > TVOC_LIMIT || eco2 > ECO2_LIMIT)) { airOn = true; Serial.println(F(">> POOR AIR (blue)")); }
    else if (airOn && tvoc < TVOC_LIMIT * 0.8 && eco2 < ECO2_LIMIT * 0.8) { airOn = false; Serial.println(F(">> air OK")); }
  }

  // ---------- DHT22 (every 2.5 s) -> yellow ----------
  if (now - tDht >= 2500) {
    tDht = now;
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) { tempC = t; hum = h; okDHT = true; } else okDHT = false;
    if (okDHT) {
      if (!coldOn && tempC < COLD_C) { coldOn = true; Serial.println(F(">> COLD (yellow)")); }
      else if (coldOn && tempC > COLD_C + 0.5) { coldOn = false; Serial.println(F(">> warm again")); }
    }
  }

  // ---------- MICS6814 (1 Hz) -> red ----------
  if (okMICS && now - tMics >= 1000) {
    tMics = now;
    float vref = ioe.getAdcVref();
    rRed = toOhms(ioe.inputAsVoltage(MICS_RED), vref);
    rOx  = toOhms(ioe.inputAsVoltage(MICS_OX), vref);
    rNh3 = toOhms(ioe.inputAsVoltage(MICS_NH3), vref);
    if (micsState == WARMING && now - micsT0 >= WARMUP_S * 1000UL) startBaseline();
    else if (micsState == BASELINE) {
      r0Sum += rRed; r0N++;
      if (now - micsT0 >= BASELINE_S * 1000UL && r0N) {
        r0 = r0Sum / r0N; micsState = RUNNING;
        Serial.print(F(">> MICS baseline R0 = ")); Serial.print(r0 / 1000.0, 1); Serial.println(F(" kOhm - gas detection active"));
        beep(1);
      }
    } else if (micsState == RUNNING && r0 > 0) {
      float ratio = rRed / r0;
      if (!gasOn && ratio < CO_RATIO) { gasOn = true; Serial.println(F(">> CO / REDUCING GAS (red)")); }
      else if (gasOn && ratio > CO_RATIO + 0.10) { gasOn = false; Serial.println(F(">> gas OK")); }
    }
  }

  // ---------- LEDs + buzzer ----------
  showLeds();
  bool anyAlarm = gasOn || coldOn || airOn;
  static bool lastAny = false;
  if (anyAlarm && !lastAny) { silenced = false; beep(3, 100); lastAlarmBeep = now; }
  else if (anyAlarm && !silenced && now - lastAlarmBeep > REPEAT_MS) { beep(3, 100); lastAlarmBeep = now; }
  if (!anyAlarm) silenced = false;
  lastAny = anyAlarm;

  // ---------- status line every 2 s ----------
  if (now - tPrint >= 2000) {
    tPrint = now;
    Serial.print(F("LED[")); Serial.print(gasOn ? 'R' : '-'); Serial.print(actOn ? 'G' : '-'); Serial.print(coldOn ? 'Y' : '-'); Serial.print(airOn ? 'B' : '-');
    Serial.print(F("] PIR ")); Serial.print(p ? F("ON ") : F("off"));
    Serial.print(F(" | T ")); if (isnan(tempC)) Serial.print(F("--")); else Serial.print(tempC, 1);
    Serial.print(F(" C RH ")); if (isnan(hum)) Serial.print(F("--")); else Serial.print(hum, 0);
    Serial.print(F("% | TVOC ")); Serial.print(tvoc); Serial.print(F(" eCO2 ")); Serial.print(eco2);
    if (okMICS) {
      Serial.print(F(" | RED ")); Serial.print(rRed / 1000.0, 1); Serial.print('k');
      if (micsState == WARMING) { Serial.print(F(" warm-up ")); Serial.print((long)WARMUP_S - (long)((now - micsT0) / 1000)); Serial.print('s'); }
      else if (micsState == BASELINE) Serial.print(F(" baseline..."));
      else { Serial.print(F(" ratio ")); Serial.print(rRed / r0, 2); }
    } else Serial.print(F(" | MICS missing"));
    if (silenced && anyAlarm) Serial.print(F(" (silenced)"));
    Serial.println();
  }
}
