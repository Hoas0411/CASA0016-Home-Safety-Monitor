// Test 04 - DHT22 temperature / humidity
// Bare 4-pin DHT22, left to right: VCC (3.3V), DATA (D4), not used, GND.
// Needs a 10k resistor between VCC and DATA.
// If it's colder than COLD_C the yellow LED (D8) turns on and it beeps once.
// The real limit is 18C, but my room is warmer than that, so I test with 25C:
// hold the sensor in your hand to warm it up and the LED goes off.

#include "src/DHT.h"   // library copied into src/, nothing to install

#define DHT_PIN 4
#define LED_YELLOW 8
#define BUZZER 5
#define COLD_C 25.0     // change back to 18 for real use

DHT dht(DHT_PIN, DHT22);
bool cold = false;

void setup() {
  Serial.begin(115200);
  pinMode(LED_YELLOW, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  dht.begin();
  delay(2000);          // the DHT22 needs a couple of seconds after power-up
  Serial.print("DHT22 test started, cold threshold ");
  Serial.print(COLD_C, 1);
  Serial.println(" C");
}

void loop() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (isnan(h) || isnan(t)) {
    // usually a loose wire or the pins in the wrong order
    Serial.println("Read failed: check DATA is on D4, VCC/GND are not swapped, wires are firm");
  } else {
    Serial.print("Temp ");
    Serial.print(t, 1);
    Serial.print(" C    Humidity ");
    Serial.print(h, 1);
    Serial.print(" %");

    if (t < COLD_C) {
      if (!cold) {
        tone(BUZZER, 4000, 150);   // only beep the moment it gets cold, not every reading
      }
      cold = true;
      digitalWrite(LED_YELLOW, HIGH);
      Serial.println("    -> COLD (yellow LED on)");
    } else {
      cold = false;
      digitalWrite(LED_YELLOW, LOW);
      Serial.println();
    }
  }

  delay(2500);   // can't read it faster than every 2 s
}
