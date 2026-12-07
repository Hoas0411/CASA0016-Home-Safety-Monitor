// Test 2: buzzer PKM22EPP-40 (piezo, external drive, resonant at 4 kHz)
// Wiring: one leg to D5, the other leg to GND (no polarity).
// Behaviour: 3 beeps at 4000 Hz, then a sweep from 2000 to 6000 Hz so you can hear
// which frequency is loudest. Repeats. Serial Monitor at 115200 shows the current frequency.

const int BUZZER = 5;

void beep(int freq, int onMs, int offMs) {
  tone(BUZZER, freq);
  delay(onMs);
  noTone(BUZZER);
  delay(offMs);
}

void setup() {
  Serial.begin(115200);
  pinMode(BUZZER, OUTPUT);
  delay(1500);
  Serial.println("Buzzer test started");
}

void loop() {
  Serial.println("4000 Hz x 3 beeps");
  for (int i = 0; i < 3; i++) beep(4000, 200, 200);
  delay(800);

  Serial.println("Sweep 2000 -> 6000 Hz");
  for (int f = 2000; f <= 6000; f += 250) {
    Serial.print(f); Serial.println(" Hz");
    beep(f, 250, 50);
  }
  delay(2000);
}
