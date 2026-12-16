// Test 02 - Grove button
// Grove cable: black -> GND, red -> 3.3V (not 5V!), yellow -> D3, white not used.
// The Grove board has its own pull-down, so the pin reads LOW normally and HIGH when pressed.
// Press it: green LED on D9 lights up and the buzzer gives a short beep.

#define BUTTON 3
#define BUZZER 5
#define LED_GREEN 9

int lastState = LOW;

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON, INPUT);   // no INPUT_PULLUP here, the board already has a pull-down
  pinMode(BUZZER, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  delay(1500);

  // quick check before you touch anything: it should read LOW
  Serial.println("=== Test 02: Grove Button v1.1 on D3 ===");
  if (digitalRead(BUTTON) == LOW) {
    Serial.println("Idle check OK: SIG is LOW when released.");
  } else {
    Serial.println("PROBLEM: SIG is HIGH while released.");
    Serial.println("  -> check that yellow (SIG) goes to D3 and red (VCC) to VCC, not swapped,");
    Serial.println("  -> or the button is being held down / stuck.");
  }
  Serial.println("Now press the button.");
}

void loop() {
  int state = digitalRead(BUTTON);

  if (state != lastState) {
    delay(30);                        // wait out the contact bounce
    state = digitalRead(BUTTON);
  }

  if (state == HIGH && lastState == LOW) {
    Serial.println("PRESSED");
    digitalWrite(LED_GREEN, HIGH);
    tone(BUZZER, 4000, 60);
  }
  if (state == LOW && lastState == HIGH) {
    Serial.println("released");
    digitalWrite(LED_GREEN, LOW);
  }

  lastState = state;
}
