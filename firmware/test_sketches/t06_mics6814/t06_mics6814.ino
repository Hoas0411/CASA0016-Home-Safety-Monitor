// Test 06 - MICS6814 gas sensor (Pimoroni breakout)
// 3-5V -> 3.3V, GND -> GND, SDA -> D11, SCL -> D12. I2C address 0x19.
// The sensor is a heated resistor: when CO / alcohol is around, its resistance drops.
// So: heat it up, measure the resistance in clean air (R0), then compare against that.
// Safe way to test: hold an alcohol wipe or hand gel 1-2 cm away. Never make real CO.

#include <Wire.h>
#include "src/IOExpander.h"   // library copied into src/

// pin numbers on the little chip on the breakout (taken from Pimoroni's Python library)
#define MICS_VREF 14
#define MICS_RED 13      // reacts to CO, alcohol, hydrogen
#define MICS_NH3 11
#define MICS_OX 12       // reacts to NO2
#define MICS_HEATER 1    // LOW = heater on

#define LED_RED 10
#define BUZZER 5
#define WARMUP_S 120     // 2 min is enough for testing, the real device waits longer
#define BASELINE_S 60
#define ALARM_RATIO 0.60 // alarm if resistance falls below 60% of R0

IOExpander ioe(Wire, 0x19);   // some newer boards use 0x18 - the scan below tells you
float r0 = 0;
bool alarmOn = false;

// turn a voltage into the sensor's resistance (the board has a 56k resistor in series)
float toOhms(int pin) {
  float vref = ioe.getAdcVref();
  float v = ioe.inputAsVoltage(pin);
  if (vref - v < 0.001) return 0;   // avoid dividing by zero
  return v * 56000.0 / (vref - v);
}

void scanI2C() {
  Serial.println("Scanning I2C bus...");
  for (int addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.print("  device at 0x");
      if (addr < 16) Serial.print("0");
      Serial.println(addr, HEX);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_RED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  delay(1500);
  Wire.begin();
  scanI2C();

  if (!ioe.initialise()) {
    Serial.println("MICS6814 not found. Check wiring; if the scan shows 0x18, change 0x19 to 0x18 above.");
    while (true) {
      delay(1000);
    }
  }
  ioe.setMode(MICS_VREF, IOExpander::PIN_ADC);
  ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
  ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);
  ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
  ioe.setMode(MICS_HEATER, IOExpander::PIN_OUT);
  ioe.output(MICS_HEATER, LOW);
  Serial.println("MICS6814 found, heater on");

  // warm up - red LED blinks so you know it's still busy
  for (int s = 0; s < WARMUP_S; s++) {
    if (s % 2 == 0) {
      digitalWrite(LED_RED, HIGH);
    } else {
      digitalWrite(LED_RED, LOW);
    }
    if (s % 10 == 0) {
      Serial.print("Warm-up: ");
      Serial.print(WARMUP_S - s);
      Serial.println(" s left");
    }
    delay(1000);
  }
  digitalWrite(LED_RED, LOW);

  // average a minute of clean air to get R0
  Serial.println("Taking baseline, keep the air clean...");
  float sum = 0;
  for (int s = 0; s < BASELINE_S; s++) {
    sum += toOhms(MICS_RED);
    delay(1000);
  }
  r0 = sum / BASELINE_S;
  Serial.print("Baseline R0 (RED) = ");
  Serial.print(r0 / 1000.0, 1);
  Serial.println(" kOhm");
  Serial.println("Now bring an alcohol wipe close to the sensor.");
}

void loop() {
  float red = toOhms(MICS_RED);
  float ox = toOhms(MICS_OX);
  float nh3 = toOhms(MICS_NH3);
  float ratio = red / r0;   // 1.0 = same as clean air, lower = more gas

  Serial.print("RED ");
  Serial.print(red / 1000.0, 1);
  Serial.print(" k   OX ");
  Serial.print(ox / 1000.0, 1);
  Serial.print(" k   NH3 ");
  Serial.print(nh3 / 1000.0, 1);
  Serial.print(" k   ratio ");
  Serial.print(ratio, 2);

  if (ratio > 0 && ratio < ALARM_RATIO) {   // 0 means a bad read, ignore it
    if (!alarmOn) {
      tone(BUZZER, 4000, 150);
    }
    alarmOn = true;
    digitalWrite(LED_RED, HIGH);
    Serial.println("   -> GAS ALARM (red LED on)");
  } else {
    alarmOn = false;
    digitalWrite(LED_RED, LOW);
    Serial.println();
  }
  delay(1000);
}
