/*
  Test 9 - red "Gas" LED on the LED driver (breadboard 2)   v2: analogWrite only (SAMD fix)

  Wiring (full_wiring_v6 / led_driver_breadboard2):
    MKR D10  -> breadboard 2 j3 -> 1k (f3-e3) -> BS170 gate (c3)
    BS170 drain (c2) = row 2  <- LED short leg (-)  at a2
    BS170 source (c4) = row 4 -> a4 -> left - rail (GND)
    LED long leg (+) at b5 <- 100R (e5-f5) <- j5 <- right + rail (3.3 V)
    GND of breadboard 2 must be connected to the main breadboard GND.

  Expected current: (3.3 V - ~2.0 V) / 100 R  ~ 13 mA.

  What it does:
    1. Blinks the LED 3 times (on 0.5 s / off 0.5 s).
    2. Then fades it up and down (PWM) until you send a command.
  Serial Monitor (115200 baud) commands:
    1 = LED on    0 = LED off    b = blink    f = fade    h = help
*/

const int LED_PIN = 10;      // D10 -> red Gas LED (through the BS170)

char mode = 'f';             // current mode: '1', '0', 'b' or 'f'
unsigned long lastStep = 0;
int level = 0;
int dir = 5;
bool blinkState = false;

void printHelp() {
  Serial.println();
  Serial.println(F("=== Test 9: red LED on D10 ==="));
  Serial.println(F("1 = on   0 = off   b = blink   f = fade   h = help"));
  Serial.println(F("If the LED never lights: swap the two LED wires (long leg must go to + / b5),"));
  Serial.println(F("then check the BS170 is flat side towards column a and GND is shared."));
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}   // wait up to 3 s for the Serial Monitor

  printHelp();
  Serial.println(F("Blinking 3 times..."));
  for (int i = 0; i < 3; i++) {
    analogWrite(LED_PIN, 255);
    Serial.println(F("  ON"));
    delay(500);
    analogWrite(LED_PIN, 0);
    Serial.println(F("  OFF"));
    delay(500);
  }
  Serial.println(F("Now fading. Send 1 / 0 / b / f to change."));
}

void loop() {
  // read commands
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '1' || c == '0' || c == 'b' || c == 'f') {
      mode = c;
      level = 0; dir = 5; blinkState = false;
      Serial.print(F("Mode: "));
      if (c == '1') Serial.println(F("ON (steady)"));
      if (c == '0') Serial.println(F("OFF"));
      if (c == 'b') Serial.println(F("BLINK"));
      if (c == 'f') Serial.println(F("FADE"));
    } else if (c == 'h') {
      printHelp();
    }
  }

  unsigned long now = millis();
  switch (mode) {
    case '1':
      analogWrite(LED_PIN, 255);              // on the SAMD, digitalWrite() cannot stop a pin
      break;                                  // after analogWrite(), so use analogWrite everywhere
    case '0':
      analogWrite(LED_PIN, 0);
      break;
    case 'b':
      if (now - lastStep >= 500) {
        lastStep = now;
        blinkState = !blinkState;
        analogWrite(LED_PIN, blinkState ? 255 : 0);
      }
      break;
    case 'f':
      if (now - lastStep >= 15) {
        lastStep = now;
        analogWrite(LED_PIN, level);          // D10 is a PWM pin on the MKR WiFi 1010
        level += dir;
        if (level >= 255) { level = 255; dir = -dir; }
        if (level <= 0)   { level = 0;   dir = -dir; }
      }
      break;
  }
}
