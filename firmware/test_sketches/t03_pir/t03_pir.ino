// Test 03 - PIR motion sensor (HC-SR501)
// VCC -> 5V rail, GND -> GND rail, OUT -> D2.
// When it sees movement the green LED (D9) comes on and it beeps once.
// The PIR needs about a minute after power-up to settle down, so we wait first.

#define PIR 2
#define BUZZER 5
#define LED_GREEN 9

int lastState = LOW;
unsigned long startTime = 0;
int count = 0;

void setup() {
  Serial.begin(115200);
  pinMode(PIR, INPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  delay(1500);

  Serial.println("PIR test: warming up for 60 s, please stay out of view...");
  while (millis() < 60000) {
    Serial.print("Warm-up: ");
    Serial.print((60000 - millis()) / 1000);
    Serial.println(" s left");
    delay(5000);
  }
  Serial.println("Warm-up done, detecting");
  tone(BUZZER, 4000, 80);
}

void loop() {
  int state = digitalRead(PIR);

  // just started seeing motion
  if (state == HIGH && lastState == LOW) {
    count++;
    startTime = millis();
    digitalWrite(LED_GREEN, HIGH);
    tone(BUZZER, 4000, 150);
    Serial.print("Motion #");
    Serial.print(count);
    Serial.print(" at ");
    Serial.print(millis() / 1000.0, 1);
    Serial.println(" s");
  }

  // motion signal finished
  if (state == LOW && lastState == HIGH) {
    digitalWrite(LED_GREEN, LOW);
    Serial.print("   signal lasted ");
    Serial.print((millis() - startTime) / 1000.0, 1);
    Serial.println(" s");
  }

  lastState = state;
  delay(20);
}
