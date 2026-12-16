// Test 05 - SGP30 air quality (TVOC + eCO2)
// VIN -> 3.3V, GND -> GND, SDA -> D11, SCL -> D12. It sits at I2C address 0x58.
// Reads once a second. If TVOC goes over the limit the blue LED (D7) comes on and it beeps.
// For the first ~15 s it always says 400 ppm / 0 ppb, that's just it warming up.

#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"   // library copied into src/

#define LED_BLUE 7
#define BUZZER 5
#define TVOC_LIMIT 660   // ppb, same as the main project

Adafruit_SGP30 sgp;
bool bad = false;

// lists everything on the I2C bus - handy when a sensor "isn't found"
void scanI2C() {
  Serial.println("Scanning I2C bus...");
  int found = 0;
  for (int addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.print("  device at 0x");
      if (addr < 16) Serial.print("0");
      Serial.println(addr, HEX);
      found++;
    }
  }
  if (found == 0) {
    Serial.println("  nothing found: check SDA/SCL wires and power");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_BLUE, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  delay(1500);
  Wire.begin();
  scanI2C();

  if (!sgp.begin()) {
    Serial.println("SGP30 not found at 0x58. Check wiring, then press reset.");
    while (true) {
      delay(1000);   // stop here, nothing else to do
    }
  }
  Serial.println("SGP30 found");
  Serial.println("Warming up (first ~15 s read 400 ppm / 0 ppb)...");
}

void loop() {
  // the SGP30 wants to be read about once a second, otherwise its baseline drifts
  if (!sgp.IAQmeasure()) {
    Serial.println("Measurement failed");
  } else {
    Serial.print("TVOC ");
    Serial.print(sgp.TVOC);
    Serial.print(" ppb    eCO2 ");
    Serial.print(sgp.eCO2);
    Serial.print(" ppm");

    if (sgp.TVOC > TVOC_LIMIT) {
      if (!bad) {
        tone(BUZZER, 4000, 150);
      }
      bad = true;
      digitalWrite(LED_BLUE, HIGH);
      Serial.println("    -> POOR AIR (blue LED on)");
    } else {
      bad = false;
      digitalWrite(LED_BLUE, LOW);
      Serial.println();
    }
  }
  delay(1000);
}
