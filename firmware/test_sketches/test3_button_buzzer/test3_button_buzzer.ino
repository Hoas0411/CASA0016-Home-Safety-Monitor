// OBSOLETE: written for the old bare 6x6 button (INPUT_PULLUP, pressed = LOW).
// The Grove button works the other way round (pressed = HIGH) - use test8_grove_button instead.
// Test 3: button + buzzer
// Wiring:
//   Button (6x6 tactile switch): one leg to D3, the diagonally opposite leg to GND (- rail).
//   No resistor needed: the code enables the internal pull-up.
//   Buzzer PKM22EPP-40: one leg to D5, the other leg to GND (no polarity).
// Behaviour:
//   Short press: one beep (4 kHz), Serial shows "Short press".
//   Hold 3 s: three beeps + all four LEDs on for 1 s (self-test), Serial shows "Long press".
// Serial Monitor at 115200.

const int BUTTON = 3;
const int BUZZER = 5;
const int LEDS[4] = {7, 8, 9, 10};
const int FREQ = 4000;            // change to the loudest frequency from test 2

const unsigned long DEBOUNCE_MS = 30;
const unsigned long LONG_MS = 3000;

int lastReading = HIGH;
int stableState = HIGH;
unsigned long lastChange = 0;
unsigned long pressStart = 0;
bool longDone = false;

void beep(int onMs) {
  tone(BUZZER, FREQ);
  delay(onMs);
  noTone(BUZZER);
}

void selfTest() {
  for (int i = 0; i < 4; i++) digitalWrite(LEDS[i], HIGH);
  for (int i = 0; i < 3; i++) { beep(120); delay(120); }
  delay(600);
  for (int i = 0; i < 4; i++) digitalWrite(LEDS[i], LOW);
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON, INPUT_PULLUP);   // released = HIGH, pressed = LOW
  pinMode(BUZZER, OUTPUT);
  for (int i = 0; i < 4; i++) { pinMode(LEDS[i], OUTPUT); digitalWrite(LEDS[i], LOW); }
  delay(1500);
  Serial.println("Button + buzzer test: short press = beep, hold 3 s = self-test");
  beep(80);                        // start-up beep
}

void loop() {
  int reading = digitalRead(BUTTON);
  if (reading != lastReading) { lastChange = millis(); lastReading = reading; }

  if (millis() - lastChange > DEBOUNCE_MS && reading != stableState) {
    stableState = reading;
    if (stableState == LOW) {                 // just pressed
      pressStart = millis();
      longDone = false;
      Serial.println("Pressed");
    } else {                                  // just released
      if (!longDone) {
        Serial.println("Short press");
        beep(150);
      }
      Serial.println("Released");
    }
  }

  if (stableState == LOW && !longDone && millis() - pressStart >= LONG_MS) {
    longDone = true;
    Serial.println("Long press (3 s): self-test");
    selfTest();
  }
}
