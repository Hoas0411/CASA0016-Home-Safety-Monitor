// Test 6: SGP30 air quality (TVOC + eCO2), I2C address 0x58
// Library: bundled in the src/ folder (keep it next to this .ino), nothing to install.
// Wiring: VIN -> 3.3 V rail, GND -> - rail, SDA -> D11 (SDA), SCL -> D12 (SCL)
// Serial Monitor at 115200.
//
// What it does:
//   1. Scans the I2C bus and lists every address it finds (SGP30 should show 0x58).
//   2. Reads TVOC and eCO2 once per second (the SGP30 needs 1 Hz readings for its internal baseline).
//   3. If TVOC > TVOC_LIMIT the blue (Air) LED turns on and the buzzer beeps once.
// Note: for the first ~15 s the SGP30 always reports eCO2 = 400 ppm and TVOC = 0 ppb. This is normal warm-up.

#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"  // library bundled in src/

const int AIR_LED = 7;        // your wiring: D10 red, D9 green, D8 yellow, D7 blue -> blue is D7
const int BUZZER = 5;
const int TVOC_LIMIT = 660;   // ppb, same threshold as the main project

Adafruit_SGP30 sgp;
bool bad = false;

void scanI2C() {
  Serial.println("Scanning I2C bus...");
  int found = 0;
  for (byte a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.print("  device at 0x"); if (a < 16) Serial.print("0"); Serial.println(a, HEX);
      found++;
    }
  }
  if (found == 0) Serial.println("  nothing found: check SDA/SCL wires and power");
}

void setup() {
  Serial.begin(115200);
  pinMode(AIR_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  delay(1500);
  Wire.begin();
  scanI2C();
  if (!sgp.begin()) {
    Serial.println("SGP30 not found at 0x58. Check wiring, then press reset.");
    while (true) delay(1000);
  }
  Serial.print("SGP30 found, serial #");
  Serial.print(sgp.serialnumber[0], HEX); Serial.print(sgp.serialnumber[1], HEX); Serial.println(sgp.serialnumber[2], HEX);
  Serial.println("Warming up (first ~15 s read 400 ppm / 0 ppb)...");
}

void loop() {
  if (!sgp.IAQmeasure()) {
    Serial.println("Measurement failed");
  } else {
    Serial.print("TVOC "); Serial.print(sgp.TVOC); Serial.print(" ppb    eCO2 "); Serial.print(sgp.eCO2); Serial.print(" ppm");
    bool nowBad = sgp.TVOC > TVOC_LIMIT;
    if (nowBad && !bad) tone(BUZZER, 4000, 150);
    bad = nowBad;
    digitalWrite(AIR_LED, bad ? HIGH : LOW);
    Serial.println(bad ? "    -> POOR AIR (blue LED on)" : "");
  }
  delay(1000);
}
