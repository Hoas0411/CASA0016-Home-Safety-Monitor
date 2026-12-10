// Test 7: MICS6814 gas sensor (Pimoroni breakout, I2C 0x19) - CO via the RED (reducing) channel
//
// The Pimoroni board uses a Nuvoton MS51 "IO Expander" chip as its ADC. Its Arduino library
// (IOExpander_Library) is bundled in the src/ folder - keep it next to this .ino, nothing to install.
//
// Wiring: 3-5V -> 3.3 V rail, GND -> - rail, SDA -> D11, SCL -> D12, INT not connected.
// Serial Monitor at 115200.
//
// What it does:
//   1. Turns the heater on and warms up for WARMUP_S seconds (red LED blinks slowly).
//   2. Averages the RED resistance for BASELINE_S seconds in clean air -> R0.
//   3. Every second prints RED / OX / NH3 resistance and the ratio Rs/R0 for RED.
//      If ratio < ALARM_RATIO the red (Gas) LED turns on and the buzzer beeps once.
// SAFE TEST: never make CO. Hold an alcohol wipe or hand sanitiser 1-2 cm from the sensor:
// alcohol is also a reducing gas, so the RED resistance drops and the ratio falls.

#include <Wire.h>
#include "src/IOExpander.h"     // library bundled in src/

// Pin numbers on the breakout's IO Expander (from Pimoroni's mics6814-python library)
const uint8_t MICS_VREF = 14;
const uint8_t MICS_RED = 13;     // reducing gases: CO, alcohol, H2
const uint8_t MICS_NH3 = 11;
const uint8_t MICS_OX = 12;      // oxidising gases: NO2
const uint8_t MICS_HEATER_EN = 1;  // LOW = heater on

const int GAS_LED = 10;          // your wiring: D10 red, D9 green, D8 yellow, D7 blue -> red is D10
const int BUZZER = 5;
const unsigned long WARMUP_S = 120;   // demo 2 min (the real device uses 10 min)
const unsigned long BASELINE_S = 60;
const float ALARM_RATIO = 0.60;

IOExpander ioe(Wire, 0x19);      // newer boards may answer at 0x18: change it here if the scan shows 0x18
float r0 = 0;
bool alarmOn = false;

float toOhms(float v, float vref) {
  if (vref - v <= 0.001) return 0;
  return v * 56000.0 / (vref - v);  // 56 kOhm load resistor on the board
}

void readAll(float &red, float &ox, float &nh3) {
  float vref = ioe.getAdcVref();
  red = toOhms(ioe.inputAsVoltage(MICS_RED), vref);
  ox  = toOhms(ioe.inputAsVoltage(MICS_OX), vref);
  nh3 = toOhms(ioe.inputAsVoltage(MICS_NH3), vref);
}

void scanI2C() {
  Serial.println("Scanning I2C bus...");
  for (byte a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { Serial.print("  device at 0x"); if (a < 16) Serial.print("0"); Serial.println(a, HEX); }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(GAS_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  delay(1500);
  Wire.begin();
  scanI2C();
  if (!ioe.initialise()) {
    Serial.println("MICS6814 not found. Check wiring; if the scan shows 0x18, change 0x19 to 0x18 above.");
    while (true) delay(1000);
  }
  ioe.setMode(MICS_VREF, IOExpander::PIN_ADC);
  ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
  ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);
  ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
  ioe.setMode(MICS_HEATER_EN, IOExpander::PIN_OUT);
  ioe.output(MICS_HEATER_EN, LOW);           // heater on
  Serial.println("MICS6814 found, heater on");

  // 1. warm-up
  for (unsigned long s = 0; s < WARMUP_S; s++) {
    digitalWrite(GAS_LED, (s % 2) ? HIGH : LOW);   // slow blink
    if (s % 10 == 0) { Serial.print("Warm-up: "); Serial.print(WARMUP_S - s); Serial.println(" s left"); }
    delay(1000);
  }
  digitalWrite(GAS_LED, LOW);

  // 2. baseline in clean air
  Serial.println("Taking baseline, keep the air clean...");
  float sum = 0;
  for (unsigned long s = 0; s < BASELINE_S; s++) {
    float red, ox, nh3; readAll(red, ox, nh3);
    sum += red; delay(1000);
  }
  r0 = sum / BASELINE_S;
  Serial.print("Baseline R0 (RED) = "); Serial.print(r0 / 1000.0, 1); Serial.println(" kOhm");
  Serial.println("Now bring an alcohol wipe close to the sensor.");
}

void loop() {
  float red, ox, nh3; readAll(red, ox, nh3);
  float ratio = (r0 > 0) ? red / r0 : 0;
  Serial.print("RED "); Serial.print(red / 1000.0, 1); Serial.print(" k   ");
  Serial.print("OX ");  Serial.print(ox / 1000.0, 1);  Serial.print(" k   ");
  Serial.print("NH3 "); Serial.print(nh3 / 1000.0, 1); Serial.print(" k   ");
  Serial.print("ratio "); Serial.print(ratio, 2);

  bool nowAlarm = ratio > 0 && ratio < ALARM_RATIO;
  if (nowAlarm && !alarmOn) tone(BUZZER, 4000, 150);
  alarmOn = nowAlarm;
  digitalWrite(GAS_LED, alarmOn ? HIGH : LOW);
  Serial.println(alarmOn ? "   -> GAS ALARM (red LED on)" : "");
  delay(1000);
}
