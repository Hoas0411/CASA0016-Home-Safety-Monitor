/*
  Test 12 - step-by-step system test

  STEP 1  LED check      : red, green, yellow, blue light up one after another, then all four together.
  STEP 2  Button check   : all LEDs on. Press the button -> all off. Press again -> all on.
                           Then the buzzer beeps twice.
  STEP 3  Simulated data : fake sensor readings are fed into the SAME alarm logic as the real sensors:
                           motion -> green, 15 C -> yellow, TVOC 900 ppb -> blue, CO ratio 0.40 -> red.
  STEP 4  Live           : the real sensors drive the LEDs (thresholds are easy to trigger at a desk).
                           Alarm (gas / cold / air): 3 beeps, repeated every 30 s.
                           Press the button -> buzzer PAUSED (LEDs stay on) until the alarm clears
                           or a different alarm starts.
                           HOLD the button 3 s -> soft power OFF (standby): LEDs, buzzer and the MICS
                           heater off, sensors not read, 5 V booster off if SHDN is wired.
                           HOLD 3 s again -> power ON (MICS warms up again).
  Optional wire for a real 5 V cut in standby: MKR D6 -> S7V8F5 SHDN (main breadboard row 30).
  (Without it everything still works; D6 then only drives the MKR's own orange LED = "on" lamp.)
  A true power-off of the whole box needs a slide switch in the battery lead.

  Serial Monitor 115200. Send 'n' to skip to the next step (e.g. if the button does not work).
  Libraries are bundled in the src/ folder - keep it next to this .ino.

  Pins (full_wiring_v7, all LEDs on 5 V / 100R / BS170):
    PIR D2 | Grove button D3 (pressed = HIGH) | DHT22 D4 | buzzer D5
    LEDs: red Gas D10, green Activity D9, yellow Cold D8, blue Air D7
    SGP30 I2C 0x58 | MICS6814 (Pimoroni) I2C 0x19
*/

#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"
#include "src/DHT.h"
#include "src/IOExpander.h"

// ---------- pins ----------
const int PIR_PIN = 2, BUTTON = 3, DHT_PIN = 4, BUZZER = 5;
const int SHDN_PIN = 6;               // optional: S7V8F5 SHDN (LOW = 5 V off). Also the MKR's built-in LED.
const unsigned long POWER_HOLD_MS = 3000;
const int LED_GAS = 10, LED_ACT = 9, LED_COLD = 8, LED_AIR = 7;
const int MAX_GAS = 150, MAX_ACT = 255, MAX_COLD = 230, MAX_AIR = 32;    // red capped (~30 mA at 255); yellow 230; blue LED is very efficient -> 32 (40 was too bright)

// ---------- thresholds (desk-friendly; real values in brackets) ----------
const float COLD_C = 25.0;        // (18.0)  warm the DHT22 with your fingers -> above 25 -> LED off
const int   TVOC_LIMIT = 200;     // (660)   breathe on the SGP30 or bring an alcohol wipe close
const int   ECO2_LIMIT = 1000;    // (1500)
const float CO_RATIO = 0.80;      // (0.60)  MICS RED Rs/R0
const unsigned long WARMUP_S = 180, BASELINE_S = 60, ACTIVITY_HOLD_S = 10;

// ---------- MICS6814 ----------
const uint8_t MICS_VREF = 14, MICS_RED = 13, MICS_NH3 = 11, MICS_OX = 12, MICS_HEATER_EN = 1;

Adafruit_SGP30 sgp;
DHT dht(DHT_PIN, DHT22);
IOExpander ioe(Wire, 0x19);
bool okSGP = false, okMICS = false;

// one set of readings, used both for fake (step 3) and real (step 4) data
struct Reading {
  bool motion;
  float tempC;        // NAN = no reading
  int tvoc, eco2;
  float coRatio;      // NAN = MICS not ready
};

// alarm state
bool gasOn = false, coldOn = false, airOn = false, actOn = false;
unsigned long lastMotion = 0;

// ---------------------------------------------------------------
void led(int pin, int maxv, bool on) { analogWrite(pin, on ? maxv : 0); }   // analogWrite only (SAMD)
void allLeds(bool on) { led(LED_GAS, MAX_GAS, on); led(LED_ACT, MAX_ACT, on); led(LED_COLD, MAX_COLD, on); led(LED_AIR, MAX_AIR, on); }
void showAlarms() { led(LED_GAS, MAX_GAS, gasOn); led(LED_ACT, MAX_ACT, actOn); led(LED_COLD, MAX_COLD, coldOn); led(LED_AIR, MAX_AIR, airOn); }
void beep(int n, int ms = 150) { for (int i = 0; i < n; i++) { tone(BUZZER, 4000); delay(ms); noTone(BUZZER); delay(ms); } }

// the alarm logic: the same function is used for simulated and real readings
void evaluate(const Reading &r, unsigned long now) {
  if (r.motion) { if (!actOn) Serial.println(F("  -> MOTION: green Activity LED on")); lastMotion = now; }
  actOn = lastMotion != 0 && now - lastMotion < ACTIVITY_HOLD_S * 1000UL;

  bool wasAlarm = gasOn || coldOn || airOn;
  if (!isnan(r.tempC)) {
    if (!coldOn && r.tempC < COLD_C) { coldOn = true; Serial.println(F("  -> COLD: yellow LED on")); }
    else if (coldOn && r.tempC > COLD_C + 0.5) { coldOn = false; Serial.println(F("  -> warm again: yellow off")); }
  }
  if (!airOn && (r.tvoc > TVOC_LIMIT || r.eco2 > ECO2_LIMIT)) { airOn = true; Serial.println(F("  -> POOR AIR: blue LED on")); }
  else if (airOn && r.tvoc < TVOC_LIMIT * 0.8 && r.eco2 < ECO2_LIMIT * 0.8) { airOn = false; Serial.println(F("  -> air OK: blue off")); }
  if (!isnan(r.coRatio)) {
    if (!gasOn && r.coRatio < CO_RATIO) { gasOn = true; Serial.println(F("  -> CO / GAS: red LED on")); }
    else if (gasOn && r.coRatio > CO_RATIO + 0.10) { gasOn = false; Serial.println(F("  -> gas OK: red off")); }
  }
  showAlarms();
  (void)wasAlarm;
}

// ---------- buzzer alarm with pause ----------
// 3 beeps when a NEW alarm starts, repeated every REPEAT_MS while it lasts.
// Button press = pause the buzzer (LEDs stay on). The pause ends when every alarm has cleared,
// or when a different alarm starts.
const unsigned long REPEAT_MS = 30000;
bool paused = false;
uint8_t lastMask = 0;
unsigned long lastBeep = 0;
uint8_t alarmMask() { return (gasOn ? 1 : 0) | (coldOn ? 2 : 0) | (airOn ? 4 : 0); }
void handleAlarm(unsigned long now) {
  uint8_t m = alarmMask();
  if (m & ~lastMask) {                       // a new alarm has appeared
    paused = false; beep(3, 100); lastBeep = now;
  } else if (m && !paused && now - lastBeep >= REPEAT_MS) {
    beep(3, 100); lastBeep = now;            // reminder every 30 s
  }
  if (!m) paused = false;                    // all clear -> next alarm beeps again
  lastMask = m;
}
// short press while an alarm is on -> pause;  hold 3 s -> standby / wake up
bool systemOn = true;
int btnStable = LOW, btnLast = LOW; unsigned long btnChange = 0, btnDownAt = 0; bool longDone = false;
void powerOff();
void powerOn();
void checkPauseButton(unsigned long now) {
  int r = digitalRead(BUTTON);
  if (r != btnLast) { btnChange = now; btnLast = r; }
  if (now - btnChange > 30 && r != btnStable) {
    btnStable = r;
    if (btnStable == HIGH) {
      btnDownAt = now; longDone = false;
      if (systemOn) {
        noTone(BUZZER);
        if (alarmMask()) { paused = true; Serial.println(F(">> BUTTON: alarm sound PAUSED (LEDs stay on until the air / temperature is OK)")); }
        else Serial.println(F(">> BUTTON pressed (hold 3 s = power off)"));
      } else Serial.println(F(">> standby - hold the button 3 s to power on"));
    }
  }
  if (btnStable == HIGH && !longDone && now - btnDownAt >= POWER_HOLD_MS) {
    longDone = true;
    if (systemOn) powerOff(); else powerOn();
  }
}

// ---------- button / serial helpers ----------
bool skipRequested() {
  while (Serial.available()) if (Serial.read() == 'n') return true;
  return false;
}
// waits for one press-and-release; returns false if 'n' was sent instead
bool waitPress() {
  while (digitalRead(BUTTON) == HIGH) { if (skipRequested()) return false; delay(5); }   // make sure it is released first
  while (true) {
    if (skipRequested()) return false;
    if (digitalRead(BUTTON) == HIGH) { delay(30); if (digitalRead(BUTTON) == HIGH) break; }
    delay(5);
  }
  while (digitalRead(BUTTON) == HIGH) delay(5);
  delay(30);
  return true;
}

// ---------- MICS (runs in the background from power-up) ----------
enum MicsState { WARMING, BASELINE, RUNNING } micsState = WARMING;
unsigned long micsT0 = 0;
float r0 = 0, r0Sum = 0, rRed = 0; unsigned long r0N = 0;
float toOhms(float v, float vref) { return (vref - v <= 0.001) ? 0 : v * 56000.0 / (vref - v); }

float micsRatio(unsigned long now) {          // returns NAN until the baseline exists
  if (!okMICS) return NAN;
  float vref = ioe.getAdcVref();
  rRed = toOhms(ioe.inputAsVoltage(MICS_RED), vref);
  if (micsState == WARMING && now - micsT0 >= WARMUP_S * 1000UL) {
    micsState = BASELINE; micsT0 = now; r0Sum = 0; r0N = 0;
    Serial.println(F(">> MICS: baseline 60 s - keep the air clean"));
  } else if (micsState == BASELINE) {
    r0Sum += rRed; r0N++;
    if (now - micsT0 >= BASELINE_S * 1000UL && r0N) {
      r0 = r0Sum / r0N; micsState = RUNNING;
      Serial.print(F(">> MICS ready, R0 = ")); Serial.print(r0 / 1000.0, 1); Serial.println(F(" kOhm"));
    }
  }
  return (micsState == RUNNING && r0 > 0) ? rRed / r0 : NAN;
}

// ---------- soft power ----------
void powerOff() {
  systemOn = false;
  gasOn = coldOn = airOn = actOn = false; paused = false; lastMask = 0; lastMotion = 0;
  noTone(BUZZER);
  tone(BUZZER, 4000, 150); delay(200); tone(BUZZER, 2500, 300); delay(350);   // falling "bye" tone
  for (int v = 255; v >= 0; v -= 15) { analogWrite(LED_GAS, v * MAX_GAS / 255); analogWrite(LED_ACT, v * MAX_ACT / 255);
                                       analogWrite(LED_COLD, v * MAX_COLD / 255); analogWrite(LED_AIR, v * MAX_AIR / 255); delay(25); }
  allLeds(false);
  if (okMICS) ioe.output(MICS_HEATER_EN, HIGH);      // heater off
  digitalWrite(SHDN_PIN, LOW);                       // 5 V booster off (if wired) + MKR LED off
  Serial.println(F("\n>> POWER OFF (standby). Hold the button 3 s to turn on."));
}
void powerOn() {
  systemOn = true;
  digitalWrite(SHDN_PIN, HIGH);                      // 5 V back on
  delay(50);
  if (okMICS) { ioe.output(MICS_HEATER_EN, LOW); micsState = WARMING; micsT0 = millis(); r0 = 0; }
  if (okSGP) sgp.IAQinit();                          // restart the SGP30 algorithm
  tone(BUZZER, 2500, 150); delay(200); tone(BUZZER, 4000, 300); delay(350);   // rising "hello" tone
  const int pins[4] = {LED_GAS, LED_ACT, LED_COLD, LED_AIR};
  const int maxs[4] = {MAX_GAS, MAX_ACT, MAX_COLD, MAX_AIR};
  for (int i = 0; i < 4; i++) { analogWrite(pins[i], maxs[i]); delay(150); analogWrite(pins[i], 0); }
  paused = false; lastMask = 0; lastMotion = 0;
  Serial.println(F("\n>> POWER ON. MICS warming up again; PIR needs ~60 s if the 5 V was off."));
}

uint32_t absHumidity(float t, float rh) {
  const float a = 216.7f * ((rh / 100.0f) * 6.112f * exp((17.62f * t) / (243.12f + t)) / (273.15f + t));
  return (uint32_t)(1000.0f * a);
}

// ---------------------------------------------------------------
void step1_leds() {
  Serial.println(F("\n===== STEP 1: LED check ====="));
  const int pins[4] = {LED_GAS, LED_ACT, LED_COLD, LED_AIR};
  const int maxs[4] = {MAX_GAS, MAX_ACT, MAX_COLD, MAX_AIR};
  const char *names[4] = {"red    Gas      (D10)", "green  Activity (D9)", "yellow Cold     (D8)", "blue   Air      (D7)"};
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < 4; i++) {
      allLeds(false);
      analogWrite(pins[i], maxs[i]);
      if (round == 0) { Serial.print(F("  ON: ")); Serial.println(names[i]); }
      delay(round == 0 ? 1200 : 300);
    }
  }
  Serial.println(F("  ON: all four"));
  allLeds(true);
  delay(1500);
  Serial.println(F("  If one did not light: check its BS170 (S -> GND rail, D -> LED short leg) and the LED direction."));
}

void step2_button() {
  Serial.println(F("\n===== STEP 2: button check ====="));
  allLeds(true);
  Serial.println(F("  All LEDs are ON. Press the button -> they should go OFF.   (send 'n' to skip)"));
  if (waitPress()) {
    allLeds(false);
    Serial.println(F("  OFF. Press the button again -> they should come back ON."));
    if (waitPress()) {
      allLeds(true);
      Serial.println(F("  ON. Button OK."));
    }
  } else Serial.println(F("  skipped"));
  delay(600);
  Serial.println(F("  Buzzer: 2 beeps"));
  beep(2, 200);
  delay(800);
  allLeds(false);
}

void step3_simulation() {
  Serial.println(F("\n===== STEP 3: simulated sensor readings ====="));
  struct Scene { const char *what; Reading r; };
  const Reading normal = {false, 22.0, 50, 450, 1.00};
  const Scene scenes[4] = {
    {"PIR: someone walks past", {true, 22.0, 50, 450, 1.00}},
    {"DHT22: room drops to 15.0 C", {false, 15.0, 50, 450, 1.00}},
    {"SGP30: TVOC 900 ppb, eCO2 1600 ppm", {false, 22.0, 900, 1600, 1.00}},
    {"MICS6814: CO ratio falls to 0.40", {false, 22.0, 50, 450, 0.40}},
  };
  gasOn = coldOn = airOn = actOn = false; lastMotion = 0; showAlarms();
  for (int i = 0; i < 4; i++) {
    if (skipRequested()) { Serial.println(F("  skipped")); break; }
    Serial.print(F("  FAKE ")); Serial.print(i + 1); Serial.print(F("/4: ")); Serial.println(scenes[i].what);
    evaluate(scenes[i].r, millis());
    handleAlarm(millis());
    delay(3000);
    Serial.println(F("  back to normal"));
    lastMotion = 0;                                   // end the fake motion straight away
    evaluate(normal, millis());
    handleAlarm(millis());
    delay(1500);
  }
  Serial.println(F("  FAKE: everything at once"));
  evaluate({true, 15.0, 900, 1600, 0.40}, millis());
  handleAlarm(millis());
  delay(3000);
  lastMotion = 0;
  evaluate(normal, millis());
  handleAlarm(millis());
  Serial.println(F("  Simulation done."));
}

// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 4000) {}
  pinMode(PIR_PIN, INPUT); pinMode(BUTTON, INPUT); pinMode(BUZZER, OUTPUT);
  pinMode(SHDN_PIN, OUTPUT); digitalWrite(SHDN_PIN, HIGH);   // 5 V booster on
  pinMode(LED_GAS, OUTPUT); pinMode(LED_ACT, OUTPUT); pinMode(LED_COLD, OUTPUT); pinMode(LED_AIR, OUTPUT);
  allLeds(false);
  Wire.begin();
  dht.begin();

  Serial.println(F("\n=== Test 12: step-by-step system test ==="));
  okSGP = sgp.begin();
  okMICS = ioe.initialise();
  if (okMICS) {                                       // start the MICS heater now, it warms up during steps 1-3
    ioe.setMode(MICS_VREF, IOExpander::PIN_ADC); ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
    ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);  ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
    ioe.setMode(MICS_HEATER_EN, IOExpander::PIN_OUT);
    ioe.output(MICS_HEATER_EN, LOW);
    micsT0 = millis();
  }
  Serial.print(F("SGP30 ")); Serial.print(okSGP ? F("found") : F("NOT found"));
  Serial.print(F(" | MICS6814 ")); Serial.println(okMICS ? F("found (heater on)") : F("NOT found"));

  step1_leds();
  step2_button();
  step3_simulation();

  Serial.println(F("\n===== STEP 4: live - real sensors drive the LEDs ====="));
  Serial.println(F("  green : wave at the PIR (needs ~60 s after power-up)"));
  Serial.print  (F("  yellow: DHT22 below ")); Serial.print(COLD_C, 0); Serial.println(F(" C (warm it with your fingers -> off)"));
  Serial.println(F("  blue  : breathe slowly on the SGP30 / alcohol wipe nearby"));
  Serial.println(F("  red   : after the MICS warm-up + baseline: alcohol wipe or smoke from a blown-out candle"));
  Serial.println(F("  button: press = pause alarm sound, HOLD 3 s = power off / on"));
  gasOn = coldOn = airOn = actOn = false; lastMotion = 0; showAlarms();
}

// ---------------------------------------------------------------
unsigned long tSgp = 0, tDht = 0, tPrint = 0;
float tempC = NAN, hum = NAN; int tvoc = 0, eco2 = 0; float ratio = NAN;

void loop() {
  unsigned long now = millis();
  if (!systemOn) { checkPauseButton(now); delay(10); return; }   // standby: only watch the button

  if (now - tDht >= 2500) {
    tDht = now;
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) { tempC = t; hum = h; }
  }
  if (now - tSgp >= 1000) {                           // SGP30 and MICS once per second
    tSgp = now;
    if (okSGP) {
      if (!isnan(tempC)) sgp.setHumidity(absHumidity(tempC, hum));
      if (sgp.IAQmeasure()) { tvoc = sgp.TVOC; eco2 = sgp.eCO2; }
    }
    ratio = micsRatio(now);
  }

  Reading r = {digitalRead(PIR_PIN) == HIGH, tempC, tvoc, eco2, ratio};
  evaluate(r, now);
  checkPauseButton(now);
  handleAlarm(now);

  if (now - tPrint >= 2000) {
    tPrint = now;
    Serial.print(F("LED[")); Serial.print(gasOn ? 'R' : '-'); Serial.print(actOn ? 'G' : '-'); Serial.print(coldOn ? 'Y' : '-'); Serial.print(airOn ? 'B' : '-');
    Serial.print(F("]  PIR ")); Serial.print(r.motion ? F("ON ") : F("off"));
    Serial.print(F("  T ")); if (isnan(tempC)) Serial.print(F("--")); else Serial.print(tempC, 1);
    Serial.print(F(" C  TVOC ")); Serial.print(tvoc); Serial.print(F("  eCO2 ")); Serial.print(eco2);
    Serial.print(F("  CO ratio "));
    if (!okMICS) Serial.print(F("(no MICS)"));
    else if (micsState == WARMING) { Serial.print(F("warm-up ")); Serial.print((long)WARMUP_S - (long)((now - micsT0) / 1000)); Serial.print('s'); }
    else if (micsState == BASELINE) Serial.print(F("baseline..."));
    else Serial.print(ratio, 2);
    if (paused && alarmMask()) Serial.print(F("  [alarm PAUSED]"));
    Serial.println();
  }
}
