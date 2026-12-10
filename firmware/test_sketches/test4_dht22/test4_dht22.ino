// Test 4: DHT22 temperature/humidity + cold LED
// Library: bundled in the src/ folder (keep it next to this .ino), nothing to install.
// Wiring (bare 4-pin DHT22): pin 1 VCC -> 3.3 V, pin 2 DATA -> D4, pin 3 not used, pin 4 GND; 10k between pin 1 and pin 2
// Serial Monitor at 115200: temperature and humidity every 2.5 s.
// When the temperature is below COLD_C the yellow (Cold) LED turns on and the buzzer beeps once.
//
// The real threshold is 18 C (UK winter indoor guidance). The room is warmer than that,
// so for testing it is set to 25 C: warm the sensor with your hand above 25 -> LED off;
// let it cool below 25 -> LED on. Set COLD_C back to 18 after testing.

#include "src/DHT.h"           // library bundled in src/

const int DHT_PIN = 4;
const int COLD_LED = 8;          // your wiring: D10 red, D9 green, D8 yellow, D7 blue -> yellow is D8
const int BUZZER = 5;
const float COLD_C = 25.0;       // test value; the real code uses 18.0

DHT dht(DHT_PIN, DHT22);
bool cold = false;

void setup() {
  Serial.begin(115200);
  pinMode(COLD_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  dht.begin();
  delay(2000);                   // DHT22 needs ~2 s after power-up
  Serial.print("DHT22 test started, cold threshold "); Serial.print(COLD_C, 1); Serial.println(" C");
}

void loop() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();   // Celsius
  if (isnan(h) || isnan(t)) {
    Serial.println("Read failed: check DATA is on D4, VCC/GND are not swapped, wires are firm");
  } else {
    Serial.print("Temp "); Serial.print(t, 1); Serial.print(" C    Humidity "); Serial.print(h, 1); Serial.print(" %");
    bool nowCold = t < COLD_C;
    if (nowCold && !cold) tone(BUZZER, 4000, 150);    // beep once when it becomes cold
    cold = nowCold;
    digitalWrite(COLD_LED, cold ? HIGH : LOW);
    Serial.println(cold ? "    -> COLD (yellow LED on)" : "");
  }
  delay(2500);                   // DHT22 can be read at most every 2 s
}
