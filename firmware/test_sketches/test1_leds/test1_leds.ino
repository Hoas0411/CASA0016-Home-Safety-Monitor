// Test 1b: drive all four LED pins (D7-D10) HIGH so you can measure with a multimeter.
// Black probe on the driver board's - rail; red probe on each BS170 leg in turn:
//   G ~3.3 V, S = 0 V, D close to 0 V  ->  that channel is OK.

void setup() {
  Serial.begin(115200);
  for (int p = 7; p <= 10; p++) {
    pinMode(p, OUTPUT);
    digitalWrite(p, HIGH);
  }
  delay(1500);
  Serial.println("D7, D8, D9 and D10 are all HIGH (3.3 V). Ready to measure.");
}

void loop() {}
