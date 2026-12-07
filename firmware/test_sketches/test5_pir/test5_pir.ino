// Test 5: PIR motion sensor HC-SR501
// Wiring: VCC -> driver board + rail (5 V), GND -> - rail, OUT -> D2
// Behaviour: motion detected -> Activity LED on + one beep; PIR signal ends -> LED off.
// Serial Monitor at 115200 shows when each trigger happened and how long it lasted.
// After power-up the PIR needs 60 s to settle; triggers during warm-up are ignored.

const int PIR = 2;
const int BUZZER = 5;
const int ACTIVITY_LED = 9;     // your wiring: D10 red, D9 green, D8 yellow, D7 blue -> green is D9
const int FREQ = 4000;
const unsigned long WARMUP_MS = 60000;

int lastState = LOW;
unsigned long riseAt = 0;
int count = 0;

void setup() {
  Serial.begin(115200);
  pinMode(PIR, INPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(ACTIVITY_LED, OUTPUT);
  digitalWrite(ACTIVITY_LED, LOW);
  delay(1500);
  Serial.println("PIR test: warming up for 60 s, please stay out of view...");
  while (millis() < WARMUP_MS) {
    Serial.print("Warm-up: "); Serial.print((WARMUP_MS - millis()) / 1000); Serial.println(" s left");
    delay(5000);
  }
  Serial.println("Warm-up done, detecting");
  tone(BUZZER, FREQ, 80);
}

void loop() {
  int s = digitalRead(PIR);
  if (s == HIGH && lastState == LOW) {               // motion just detected
    count++;
    riseAt = millis();
    digitalWrite(ACTIVITY_LED, HIGH);
    tone(BUZZER, FREQ, 150);                         // short beep, non-blocking
    Serial.print("Motion #"); Serial.print(count); Serial.print(" at ");
    Serial.print(millis() / 1000.0, 1); Serial.println(" s");
  }
  if (s == LOW && lastState == HIGH) {               // signal ended
    digitalWrite(ACTIVITY_LED, LOW);
    Serial.print("   signal lasted "); Serial.print((millis() - riseAt) / 1000.0, 1); Serial.println(" s");
  }
  lastState = s;
  delay(20);
}
