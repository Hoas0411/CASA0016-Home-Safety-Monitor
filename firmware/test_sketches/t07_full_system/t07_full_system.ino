/*
  Test 07 - whole system, step by step

  Step 1: LEDs light up one by one (red, green, yellow, blue), then all together.
  Step 2: all LEDs on - press the button, they go off - press again, back on. Then 2 beeps.
  Step 3: fake sensor readings go through the same alarm code as the real ones,
          so you can check every LED reacts without needing real gas or a cold room.
  Step 4: real sensors drive the LEDs.
          Alarm (gas / cold / air) = 3 beeps, repeated every 30 s.
          Short press = stop the beeping (LEDs stay on).
          Hold 3 s = standby, hold 3 s again = back on.

  The thresholds are set low so you can trigger them at a desk (real values in brackets).
  Pins: PIR D2, button D3, DHT22 D4, buzzer D5
        LEDs: red D10 (gas), green D9 (activity), yellow D8 (cold), blue D7 (air)
        SGP30 and MICS6814 on I2C
  Libraries are copied into src/, keep that folder next to this file.
*/

#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"
#include "src/DHT.h"
#include "src/IOExpander.h"

#define PIR_PIN 2
#define BUTTON 3
#define DHT_PIN 4
#define BUZZER 5
#define SHDN_PIN 6        // optional wire to the 5V booster's SHDN pin (LOW = 5V off)

#define LED_GAS 10
#define LED_ACT 9
#define LED_COLD 8
#define LED_AIR 7

// max brightness for each LED (0-255) - the red and blue ones are much brighter than the others
#define MAX_GAS 150
#define MAX_ACT 255
#define MAX_COLD 230
#define MAX_AIR 32

// desk-friendly thresholds (real values in brackets)
#define COLD_C 25.0       // (18)   warm the DHT22 in your hand to turn it off
#define TVOC_LIMIT 200    // (660)  breathe on the SGP30
#define ECO2_LIMIT 1000   // (1500)
#define CO_RATIO 0.80     // (0.60) MICS resistance compared to clean air

#define WARMUP_S 180          // MICS heater warm-up
#define BASELINE_S 60         // then a minute of clean air to get R0
#define ACTIVITY_HOLD_S 10    // green LED stays on this long after motion
#define REPEAT_MS 30000       // repeat the alarm beeps every 30 s
#define POWER_HOLD_MS 3000    // hold the button this long for standby

// pin numbers on the MICS breakout
#define MICS_VREF 14
#define MICS_RED 13
#define MICS_NH3 11
#define MICS_OX 12
#define MICS_HEATER 1

Adafruit_SGP30 sgp;
DHT dht(DHT_PIN, DHT22);
IOExpander ioe(Wire, 0x19);
bool sgpFound = false;
bool micsFound = false;

// one set of readings - used for both the fake ones (step 3) and the real ones (step 4)
struct Reading {
  bool motion;
  float tempC;      // NAN if the DHT22 didn't answer
  int tvoc;
  int eco2;
  float coRatio;    // NAN while the MICS is still warming up
};

bool gasOn = false;
bool coldOn = false;
bool airOn = false;
bool actOn = false;
unsigned long lastMotion = 0;

// ---------- LEDs and buzzer ----------

// note: on this board, once you've used analogWrite on a pin, digitalWrite can't turn it off,
// so I only use analogWrite for the LEDs
void led(int pin, int brightness, bool on) {
  if (on) {
    analogWrite(pin, brightness);
  } else {
    analogWrite(pin, 0);
  }
}

void allLeds(bool on) {
  led(LED_GAS, MAX_GAS, on);
  led(LED_ACT, MAX_ACT, on);
  led(LED_COLD, MAX_COLD, on);
  led(LED_AIR, MAX_AIR, on);
}

void showAlarms() {
  led(LED_GAS, MAX_GAS, gasOn);
  led(LED_ACT, MAX_ACT, actOn);
  led(LED_COLD, MAX_COLD, coldOn);
  led(LED_AIR, MAX_AIR, airOn);
}

void beep(int times, int ms) {
  for (int i = 0; i < times; i++) {
    tone(BUZZER, 4000);
    delay(ms);
    noTone(BUZZER);
    delay(ms);
  }
}

// ---------- alarm logic ----------
// Each alarm switches on at the limit but only switches off a bit past it,
// otherwise the LED flickers when the reading sits right on the line.

void evaluate(Reading r, unsigned long now) {
  if (r.motion) {
    if (!actOn) Serial.println("  -> MOTION: green Activity LED on");
    lastMotion = now;
  }
  actOn = (lastMotion != 0 && now - lastMotion < ACTIVITY_HOLD_S * 1000UL);

  if (!isnan(r.tempC)) {
    if (!coldOn && r.tempC < COLD_C) {
      coldOn = true;
      Serial.println("  -> COLD: yellow LED on");
    } else if (coldOn && r.tempC > COLD_C + 0.5) {
      coldOn = false;
      Serial.println("  -> warm again: yellow off");
    }
  }

  if (!airOn && (r.tvoc > TVOC_LIMIT || r.eco2 > ECO2_LIMIT)) {
    airOn = true;
    Serial.println("  -> POOR AIR: blue LED on");
  } else if (airOn && r.tvoc < TVOC_LIMIT * 0.8 && r.eco2 < ECO2_LIMIT * 0.8) {
    airOn = false;
    Serial.println("  -> air OK: blue off");
  }

  if (!isnan(r.coRatio)) {
    if (!gasOn && r.coRatio < CO_RATIO) {
      gasOn = true;
      Serial.println("  -> CO / GAS: red LED on");
    } else if (gasOn && r.coRatio > CO_RATIO + 0.10) {
      gasOn = false;
      Serial.println("  -> gas OK: red off");
    }
  }

  showAlarms();
}

// ---------- buzzer: beep on a new alarm, repeat every 30 s, button pauses it ----------

bool paused = false;
int lastMask = 0;
unsigned long lastBeep = 0;

// packs the three alarms into one number so it's easy to spot a new one
int alarmMask() {
  int m = 0;
  if (gasOn) m += 1;
  if (coldOn) m += 2;
  if (airOn) m += 4;
  return m;
}

void handleAlarm(unsigned long now) {
  int m = alarmMask();
  bool newAlarm = (m & ~lastMask) != 0;   // a bit that wasn't on last time

  if (newAlarm) {
    paused = false;                       // a different alarm always beeps, even if paused
    beep(3, 100);
    lastBeep = now;
  } else if (m != 0 && !paused && now - lastBeep >= REPEAT_MS) {
    beep(3, 100);
    lastBeep = now;
  }

  if (m == 0) paused = false;             // all clear, so the next alarm beeps again
  lastMask = m;
}

// ---------- button: short press = pause the beeping, hold 3 s = standby / on ----------

bool systemOn = true;
int btnState = LOW;
int btnLast = LOW;
unsigned long btnChangedAt = 0;
unsigned long btnDownAt = 0;
bool holdHandled = false;

void powerOff();
void powerOn();

void checkButton(unsigned long now) {
  int r = digitalRead(BUTTON);
  if (r != btnLast) {
    btnChangedAt = now;
    btnLast = r;
  }

  // only accept the new state once it's been steady for 30 ms (contact bounce)
  if (now - btnChangedAt > 30 && r != btnState) {
    btnState = r;
    if (btnState == HIGH) {
      btnDownAt = now;
      holdHandled = false;
      if (systemOn) {
        noTone(BUZZER);
        if (alarmMask() != 0) {
          paused = true;
          Serial.println(">> BUTTON: alarm sound PAUSED (LEDs stay on until the air / temperature is OK)");
        } else {
          Serial.println(">> BUTTON pressed (hold 3 s = power off)");
        }
      } else {
        Serial.println(">> standby - hold the button 3 s to power on");
      }
    }
  }

  // still held after 3 s -> toggle standby (only once per hold)
  if (btnState == HIGH && !holdHandled && now - btnDownAt >= POWER_HOLD_MS) {
    holdHandled = true;
    if (systemOn) {
      powerOff();
    } else {
      powerOn();
    }
  }
}

// waits for one press and release (used in step 2)
void waitPress() {
  while (digitalRead(BUTTON) == HIGH) delay(5);   // in case it's already held
  while (digitalRead(BUTTON) == LOW) delay(5);
  delay(30);
  while (digitalRead(BUTTON) == HIGH) delay(5);
  delay(30);
}

// ---------- MICS6814 ----------
// It warms up in the background from power-on, then takes a clean-air baseline (R0).

int micsState = 0;        // 0 = warming up, 1 = taking baseline, 2 = ready
unsigned long micsStart = 0;
float r0 = 0;
float r0Sum = 0;
int r0Count = 0;

// the breakout has a 56k resistor in series with the sensor
float toOhms(float v, float vref) {
  if (vref - v <= 0.001) return 0;
  return v * 56000.0 / (vref - v);
}

float micsRatio(unsigned long now) {
  if (!micsFound) return NAN;

  float vref = ioe.getAdcVref();
  float rRed = toOhms(ioe.inputAsVoltage(MICS_RED), vref);

  if (micsState == 0 && now - micsStart >= WARMUP_S * 1000UL) {
    micsState = 1;
    micsStart = now;
    r0Sum = 0;
    r0Count = 0;
    Serial.println(">> MICS: baseline 60 s - keep the air clean");
  } else if (micsState == 1) {
    r0Sum += rRed;
    r0Count++;
    if (now - micsStart >= BASELINE_S * 1000UL) {
      r0 = r0Sum / r0Count;
      micsState = 2;
      Serial.print(">> MICS ready, R0 = ");
      Serial.print(r0 / 1000.0, 1);
      Serial.println(" kOhm");
    }
  }

  if (micsState == 2 && r0 > 0) {
    return rRed / r0;
  }
  return NAN;
}

// ---------- standby ----------

void powerOff() {
  systemOn = false;
  gasOn = false;
  coldOn = false;
  airOn = false;
  actOn = false;
  paused = false;
  lastMask = 0;
  lastMotion = 0;

  // "bye" sound going down, and fade the LEDs out
  noTone(BUZZER);
  tone(BUZZER, 4000, 150);
  delay(200);
  tone(BUZZER, 2500, 300);
  delay(350);
  for (int v = 255; v >= 0; v -= 15) {
    analogWrite(LED_GAS, v * MAX_GAS / 255);
    analogWrite(LED_ACT, v * MAX_ACT / 255);
    analogWrite(LED_COLD, v * MAX_COLD / 255);
    analogWrite(LED_AIR, v * MAX_AIR / 255);
    delay(25);
  }
  allLeds(false);

  if (micsFound) ioe.output(MICS_HEATER, HIGH);   // heater off, it's the biggest power user
  digitalWrite(SHDN_PIN, LOW);                    // 5V booster off (if that wire is there)
  Serial.println();
  Serial.println(">> POWER OFF (standby). Hold the button 3 s to turn on.");
}

void powerOn() {
  systemOn = true;
  digitalWrite(SHDN_PIN, HIGH);
  delay(50);

  if (micsFound) {
    ioe.output(MICS_HEATER, LOW);   // heater back on, so it has to warm up again
    micsState = 0;
    micsStart = millis();
    r0 = 0;
  }
  if (sgpFound) sgp.IAQinit();

  // "hello" sound going up, and a quick LED walk
  tone(BUZZER, 2500, 150);
  delay(200);
  tone(BUZZER, 4000, 300);
  delay(350);
  led(LED_GAS, MAX_GAS, true);   delay(150); led(LED_GAS, MAX_GAS, false);
  led(LED_ACT, MAX_ACT, true);   delay(150); led(LED_ACT, MAX_ACT, false);
  led(LED_COLD, MAX_COLD, true); delay(150); led(LED_COLD, MAX_COLD, false);
  led(LED_AIR, MAX_AIR, true);   delay(150); led(LED_AIR, MAX_AIR, false);

  paused = false;
  lastMask = 0;
  lastMotion = 0;
  Serial.println();
  Serial.println(">> POWER ON. MICS warming up again; PIR needs ~60 s if the 5 V was off.");
}

// the SGP30 is more accurate if you tell it the humidity (in mg/m3, hence this formula)
uint32_t absHumidity(float t, float rh) {
  float a = 216.7 * ((rh / 100.0) * 6.112 * exp((17.62 * t) / (243.12 + t)) / (273.15 + t));
  return (uint32_t)(1000.0 * a);
}

// ---------- the four steps ----------

void step1_leds() {
  Serial.println();
  Serial.println("===== STEP 1: LED check =====");

  Serial.println("  ON: red    Gas      (D10)");
  allLeds(false); led(LED_GAS, MAX_GAS, true); delay(1200);
  Serial.println("  ON: green  Activity (D9)");
  allLeds(false); led(LED_ACT, MAX_ACT, true); delay(1200);
  Serial.println("  ON: yellow Cold     (D8)");
  allLeds(false); led(LED_COLD, MAX_COLD, true); delay(1200);
  Serial.println("  ON: blue   Air      (D7)");
  allLeds(false); led(LED_AIR, MAX_AIR, true); delay(1200);

  Serial.println("  ON: all four");
  allLeds(true);
  delay(1500);
  Serial.println("  If one did not light: check its BS170 (S -> GND rail, D -> LED short leg) and the LED direction.");
}

void step2_button() {
  Serial.println();
  Serial.println("===== STEP 2: button check =====");
  allLeds(true);
  Serial.println("  All LEDs are ON. Press the button -> they should go OFF.");
  waitPress();
  allLeds(false);
  Serial.println("  OFF. Press the button again -> they should come back ON.");
  waitPress();
  allLeds(true);
  Serial.println("  ON. Button OK.");

  delay(600);
  Serial.println("  Buzzer: 2 beeps");
  beep(2, 200);
  delay(800);
  allLeds(false);
}

// play one fake reading, then go back to normal
void fakeScene(const char *what, Reading r, Reading normal) {
  Serial.print("  FAKE: ");
  Serial.println(what);
  evaluate(r, millis());
  handleAlarm(millis());
  delay(3000);

  Serial.println("  back to normal");
  lastMotion = 0;   // end the fake motion straight away
  evaluate(normal, millis());
  handleAlarm(millis());
  delay(1500);
}

void step3_simulation() {
  Serial.println();
  Serial.println("===== STEP 3: simulated sensor readings =====");
  //                   motion temp  tvoc eco2  co ratio
  Reading normal     = {false, 22.0, 50,  450,  1.00};
  Reading motion     = {true,  22.0, 50,  450,  1.00};
  Reading coldRoom   = {false, 15.0, 50,  450,  1.00};
  Reading badAir     = {false, 22.0, 900, 1600, 1.00};
  Reading gas        = {false, 22.0, 50,  450,  0.40};
  Reading everything = {true,  15.0, 900, 1600, 0.40};

  gasOn = false;
  coldOn = false;
  airOn = false;
  actOn = false;
  lastMotion = 0;
  showAlarms();

  fakeScene("PIR: someone walks past", motion, normal);
  fakeScene("DHT22: room drops to 15.0 C", coldRoom, normal);
  fakeScene("SGP30: TVOC 900 ppb, eCO2 1600 ppm", badAir, normal);
  fakeScene("MICS6814: CO ratio falls to 0.40", gas, normal);
  fakeScene("everything at once", everything, normal);
  Serial.println("  Simulation done.");
}

// ---------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  delay(2000);

  pinMode(PIR_PIN, INPUT);
  pinMode(BUTTON, INPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(SHDN_PIN, OUTPUT);
  digitalWrite(SHDN_PIN, HIGH);   // 5V booster on
  pinMode(LED_GAS, OUTPUT);
  pinMode(LED_ACT, OUTPUT);
  pinMode(LED_COLD, OUTPUT);
  pinMode(LED_AIR, OUTPUT);
  allLeds(false);

  Wire.begin();
  dht.begin();

  Serial.println();
  Serial.println("=== Test 07: step-by-step system test ===");
  sgpFound = sgp.begin();
  micsFound = ioe.initialise();

  // start heating the MICS now, so it warms up while steps 1-3 run
  if (micsFound) {
    ioe.setMode(MICS_VREF, IOExpander::PIN_ADC);
    ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
    ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);
    ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
    ioe.setMode(MICS_HEATER, IOExpander::PIN_OUT);
    ioe.output(MICS_HEATER, LOW);
    micsStart = millis();
  }

  Serial.print("SGP30 ");
  if (sgpFound) Serial.print("found"); else Serial.print("NOT found");
  Serial.print(" | MICS6814 ");
  if (micsFound) Serial.println("found (heater on)"); else Serial.println("NOT found");

  step1_leds();
  step2_button();
  step3_simulation();

  Serial.println();
  Serial.println("===== STEP 4: live - real sensors drive the LEDs =====");
  Serial.println("  green : wave at the PIR (needs ~60 s after power-up)");
  Serial.println("  yellow: DHT22 below 25 C (warm it with your fingers -> off)");
  Serial.println("  blue  : breathe slowly on the SGP30 / alcohol wipe nearby");
  Serial.println("  red   : after the MICS warm-up + baseline: alcohol wipe or smoke from a blown-out candle");
  Serial.println("  button: press = pause alarm sound, HOLD 3 s = power off / on");

  gasOn = false;
  coldOn = false;
  airOn = false;
  actOn = false;
  lastMotion = 0;
  showAlarms();
}

unsigned long lastSgp = 0;
unsigned long lastDht = 0;
unsigned long lastPrint = 0;
float tempC = NAN;
float hum = NAN;
int tvoc = 0;
int eco2 = 0;
float ratio = NAN;

void loop() {
  unsigned long now = millis();

  // in standby only the button matters
  if (!systemOn) {
    checkButton(now);
    delay(10);
    return;
  }

  // DHT22 can only be read every 2 s or so
  if (now - lastDht >= 2500) {
    lastDht = now;
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) {
      tempC = t;
      hum = h;
    }
  }

  // SGP30 and MICS once a second
  if (now - lastSgp >= 1000) {
    lastSgp = now;
    if (sgpFound) {
      if (!isnan(tempC)) sgp.setHumidity(absHumidity(tempC, hum));
      if (sgp.IAQmeasure()) {
        tvoc = sgp.TVOC;
        eco2 = sgp.eCO2;
      }
    }
    ratio = micsRatio(now);
  }

  Reading r;
  r.motion = (digitalRead(PIR_PIN) == HIGH);
  r.tempC = tempC;
  r.tvoc = tvoc;
  r.eco2 = eco2;
  r.coRatio = ratio;

  evaluate(r, now);
  checkButton(now);
  handleAlarm(now);

  // status line every 2 s
  if (now - lastPrint >= 2000) {
    lastPrint = now;

    Serial.print("LED[");
    if (gasOn) Serial.print('R'); else Serial.print('-');
    if (actOn) Serial.print('G'); else Serial.print('-');
    if (coldOn) Serial.print('Y'); else Serial.print('-');
    if (airOn) Serial.print('B'); else Serial.print('-');
    Serial.print("]  PIR ");
    if (r.motion) Serial.print("ON "); else Serial.print("off");

    Serial.print("  T ");
    if (isnan(tempC)) Serial.print("--"); else Serial.print(tempC, 1);
    Serial.print(" C  TVOC ");
    Serial.print(tvoc);
    Serial.print("  eCO2 ");
    Serial.print(eco2);

    Serial.print("  CO ratio ");
    if (!micsFound) {
      Serial.print("(no MICS)");
    } else if (micsState == 0) {
      Serial.print("warm-up ");
      Serial.print((long)WARMUP_S - (long)((now - micsStart) / 1000));
      Serial.print("s");
    } else if (micsState == 1) {
      Serial.print("baseline...");
    } else {
      Serial.print(ratio, 2);
    }

    if (paused && alarmMask() != 0) Serial.print("  [alarm PAUSED]");
    Serial.println();
  }
}
