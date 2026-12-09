// Test 8: Grove Button v1.1 (new button module)
//
// Wiring (Grove cable colours):
//   black  (GND) -> MKR GND
//   red    (VCC) -> MKR VCC  (3.3 V)   !! NOT 5V: the signal would then be 5 V and can damage the MKR pin
//   white  (NC)  -> not connected
//   yellow (SIG) -> MKR D3
//   Buzzer stays on D5, green LED (Activity) stays on D9 - same as the earlier tests.
//
// How this module works: the board has its own 10k pull-down resistor (R2).
//   released -> SIG = LOW, pressed -> SIG = HIGH.
//   This is the opposite of the old bare button (INPUT_PULLUP, pressed = LOW),
//   so the pin is set to a plain INPUT here.
//
// What you should see in the Serial Monitor (115200 baud):
//   - a status line every 2 s with the raw pin level (should be 0 while you do not touch it)
//   - "PRESSED  #n" + a short beep + green LED on when you press
//   - "released, held for ... ms" when you let go
//   - after 5 presses: "TEST PASSED"

const int BUTTON = 3;
const int BUZZER = 5;
const int LED_GREEN = 9;

const unsigned long DEBOUNCE_MS = 30;

int stableState = LOW;           // debounced state
int lastReading = LOW;
unsigned long lastChange = 0;
unsigned long pressedAt = 0;
unsigned long lastStatus = 0;
int presses = 0;
bool passed = false;

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 4000) { }   // wait up to 4 s for the Serial Monitor

  pinMode(BUTTON, INPUT);        // the module already has a pull-down
  pinMode(BUZZER, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  digitalWrite(LED_GREEN, LOW);

  Serial.println();
  Serial.println("=== Test 8: Grove Button v1.1 on D3 ===");
  Serial.println("Do NOT touch the button for 2 seconds...");

  // idle check: count how often the pin reads HIGH while nobody presses it
  int highs = 0;
  for (int i = 0; i < 200; i++) {
    if (digitalRead(BUTTON) == HIGH) highs++;
    delay(10);
  }
  if (highs == 0) {
    Serial.println("Idle check OK: SIG is LOW when released.");
  } else if (highs == 200) {
    Serial.println("PROBLEM: SIG is always HIGH while released.");
    Serial.println("  -> check that yellow (SIG) goes to D3 and red (VCC) to VCC, not swapped,");
    Serial.println("  -> or the button is being held down / stuck.");
  } else {
    Serial.print("PROBLEM: SIG is unstable while released (HIGH ");
    Serial.print(highs);
    Serial.println(" of 200 reads).");
    Serial.println("  -> black (GND) is probably not connected: the pull-down has no ground.");
  }

  tone(BUZZER, 4000, 80);        // short start-up beep (the PKM22EPP-40 is loudest near 4 kHz)
  Serial.println("Now press the button 5 times.");
  lastReading = digitalRead(BUTTON);
  stableState = lastReading;
}

void loop() {
  int reading = digitalRead(BUTTON);

  if (reading != lastReading) {          // something changed: restart the debounce timer
    lastChange = millis();
    lastReading = reading;
  }

  if (millis() - lastChange > DEBOUNCE_MS && reading != stableState) {
    stableState = reading;
    if (stableState == HIGH) {           // pressed
      presses++;
      pressedAt = millis();
      digitalWrite(LED_GREEN, HIGH);
      tone(BUZZER, 4000, 60);
      Serial.print("PRESSED  #");
      Serial.println(presses);
    } else {                             // released
      digitalWrite(LED_GREEN, LOW);
      Serial.print("released, held for ");
      Serial.print(millis() - pressedAt);
      Serial.println(" ms");
      if (presses >= 5 && !passed) {
        passed = true;
        Serial.println("TEST PASSED: the button works (5 clean presses).");
        tone(BUZZER, 3000, 120); delay(160);
        tone(BUZZER, 4000, 120);
      }
    }
  }

  if (millis() - lastStatus > 2000) {    // heartbeat so you can see the raw level
    lastStatus = millis();
    Serial.print("status: raw D3 = ");
    Serial.print(digitalRead(BUTTON));
    Serial.print(", presses so far = ");
    Serial.println(presses);
  }
}
