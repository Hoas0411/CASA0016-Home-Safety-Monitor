// Test 01 - buzzer
// Buzzer on D5, other leg to GND (either way round is fine).
// It just beeps 3 times at 4 kHz, waits, and does it again.

#define BUZZER 5

void setup() {
  Serial.begin(115200);
  pinMode(BUZZER, OUTPUT);
  delay(1500);
  Serial.println("Buzzer test started");
}

void loop() {
  Serial.println("4000 Hz x 3 beeps");
  for (int i = 0; i < 3; i++) {
    tone(BUZZER, 4000);   // 4 kHz is where this buzzer is loudest
    delay(200);
    noTone(BUZZER);
    delay(200);
  }
  delay(2000);
}
