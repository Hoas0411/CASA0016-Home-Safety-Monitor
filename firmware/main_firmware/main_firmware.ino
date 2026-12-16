/*
  CASA0016 Home Safety Monitor  -  "dachshund" box for an older person living alone
  -------------------------------------------------------------------------------
  Local alarms (work with or without WiFi):
    red    LED D10  Gas      MICS6814 RED channel Rs/R0 below CO_RATIO (CO / combustion gas)
    green  LED D9   Activity PIR saw motion in the last ACTIVITY_HOLD_S seconds;
                             blinks (with beeps) when there has been no movement for INACTIVE_S (3 h);
                             this alarm stays on until someone presses the button (a "I'm OK" check-in)
    yellow LED D8   Cold     DHT22 below COLD_C
    blue   LED D7   Air      SGP30 TVOC or eCO2 above the limit
  Buzzer D5: 3 beeps when a gas / cold / air / no-movement alarm starts, repeated every 30 s.
  Grove button D3: short press = pause the sound (LEDs stay on)
                   hold 3 s    = soft power off / on (standby)

  Network: every 10 s (and at once when an alarm changes) a JSON message is
  published to the public HiveMQ broker:
      <MQTT_TOPIC_BASE>/data    retained JSON with all readings
      <MQTT_TOPIC_BASE>/status  retained "online" / "standby" / "offline" (last will)
  The website / PWA in /docs subscribes to these topics.

  Files:  config.h            thresholds, calibration, broker, topic
          arduino_secrets.h   WiFi name + password (copy arduino_secrets.h.example, NOT on GitHub)
          src/                bundled libraries (Adafruit SGP30 + BusIO, DHT, Pimoroni IOExpander,
                              PubSubClient, WiFiNINA 1.8.14) - nothing to install
*/

#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"
#include "src/DHT.h"
#include "src/IOExpander.h"
#include "src/WiFiNINA/WiFiNINA.h"
#include "src/PubSubClient.h"
#include "config.h"
#include "arduino_secrets.h"

// ---------- pins ----------
const int PIR_PIN = 2, BUTTON = 3, DHT_PIN = 4, BUZZER = 5;
const int SHDN_PIN = 6;               // optional: S7V8F5 SHDN (LOW = 5 V off); also the MKR's on-board LED
const int LED_GAS = 10, LED_ACT = 9, LED_COLD = 8, LED_AIR = 7;
const int MAX_GAS = 150, MAX_ACT = 255, MAX_COLD = 230, MAX_AIR = 32;   // brightness caps (analogWrite)
const uint8_t MICS_VREF = 14, MICS_RED = 13, MICS_HEATER_EN = 1;

Adafruit_SGP30 sgp;
DHT dht(DHT_PIN, DHT22);
IOExpander ioe(Wire, 0x19);
bool okSGP = false, okMICS = false;

WiFiClient net;
PubSubClient mqtt(net);
String topicData = String(MQTT_TOPIC_BASE) + "/data";
String topicStatus = String(MQTT_TOPIC_BASE) + "/status";
String clientId;

// ---------- state ----------
bool systemOn = true;
bool gasOn = false, coldOn = false, airOn = false, actOn = false, inactiveOn = false;
bool motionNow = false;
unsigned long lastMotion = 0;
unsigned long onSince = 0;          // power-on or last button check-in: the no-movement timer starts here
float tempC = NAN, hum = NAN; int tvoc = 0, eco2 = 0; float coRatio = NAN;

// ---------------------------------------------------------------
void led(int pin, int maxv, bool on) { analogWrite(pin, on ? maxv : 0); }   // SAMD: analogWrite only
void allLeds(bool on) { led(LED_GAS, MAX_GAS, on); led(LED_ACT, MAX_ACT, on); led(LED_COLD, MAX_COLD, on); led(LED_AIR, MAX_AIR, on); }
void showAlarms() {
  bool blink = (millis() / 500) % 2;                       // green blinks while nobody has moved for INACTIVE_S
  led(LED_GAS, MAX_GAS, gasOn); led(LED_ACT, MAX_ACT, actOn || (inactiveOn && blink));
  led(LED_COLD, MAX_COLD, coldOn); led(LED_AIR, MAX_AIR, airOn);
}
void beep(int n, int ms = 100) { for (int i = 0; i < n; i++) { tone(BUZZER, 4000); delay(ms); noTone(BUZZER); delay(ms); } }

// ---------- alarm logic (with hysteresis so LEDs do not flicker) ----------
void evaluate(unsigned long now) {
  if (motionNow) lastMotion = now;
  actOn = lastMotion != 0 && now - lastMotion < ACTIVITY_HOLD_S * 1000UL;
  unsigned long lastSeen = max(lastMotion, onSince);
  // latched: once on, only the button clears it, so a pet, curtain or heater can't switch it off
  if (!inactiveOn && now - lastSeen >= INACTIVE_S * 1000UL) inactiveOn = true;

  if (!isnan(tempC)) {
    if (!coldOn && tempC < COLD_C) coldOn = true;
    else if (coldOn && tempC > COLD_C + 0.5) coldOn = false;
  }
  if (!airOn && (tvoc > TVOC_LIMIT || eco2 > ECO2_LIMIT)) airOn = true;
  else if (airOn && tvoc < TVOC_LIMIT * 0.8 && eco2 < ECO2_LIMIT * 0.8) airOn = false;
  if (!isnan(coRatio)) {
    if (!gasOn && coRatio < CO_RATIO) gasOn = true;
    else if (gasOn && coRatio > CO_RATIO + 0.10) gasOn = false;
  }
  showAlarms();
}

// ---------- buzzer with pause ----------
bool paused = false;
uint8_t lastMask = 0;
unsigned long lastBeep = 0;
uint8_t alarmMask() { return (gasOn ? 1 : 0) | (coldOn ? 2 : 0) | (airOn ? 4 : 0) | (inactiveOn ? 32 : 0); }
void handleAlarm(unsigned long now) {
  uint8_t m = alarmMask();
  if (m & ~lastMask) { paused = false; beep(3); lastBeep = now; }          // a new alarm
  else if (m && !paused && now - lastBeep >= ALARM_REPEAT_MS) { beep(3); lastBeep = now; }
  if (!m) paused = false;
  lastMask = m;
}

// ---------- MICS6814 ----------
enum MicsState { MICS_NONE, WARMING, BASELINE, RUNNING } micsState = MICS_NONE;
unsigned long micsT0 = 0;
float r0Red = 0, sumRed = 0; unsigned long nR0 = 0;
// only the RED (CO) channel is used. OX (NO2) and NH3 were dropped - see README, "Future work".
float toOhms(float v, float vref) { return (vref - v <= 0.001) ? 0 : v * 56000.0 / (vref - v); }

void micsStart() {
  if (!okMICS) { micsState = MICS_NONE; return; }
  ioe.output(MICS_HEATER_EN, LOW);                    // heater on
  micsState = WARMING; micsT0 = millis();
  coRatio = NAN;
}
void micsUpdate(unsigned long now) {
  if (!okMICS) return;
  float vref = ioe.getAdcVref();
  float rRed = toOhms(ioe.inputAsVoltage(MICS_RED), vref);
  if (micsState == WARMING && now - micsT0 >= MICS_WARMUP_S * 1000UL) {
    if (MICS_R0_RED > 0) {                            // calibrated R0 from config.h
      r0Red = MICS_R0_RED; micsState = RUNNING;
      Serial.println(F(">> MICS ready (calibrated R0)"));
    } else {
      micsState = BASELINE; micsT0 = now; sumRed = 0; nR0 = 0;
      Serial.println(F(">> MICS: measuring R0 for 60 s"));
    }
  } else if (micsState == BASELINE) {
    sumRed += rRed; nR0++;
    if (now - micsT0 >= MICS_BASELINE_S * 1000UL && nR0) {
      r0Red = sumRed / nR0; micsState = RUNNING;
      Serial.print(F(">> MICS ready, R0 red = ")); Serial.print(r0Red / 1000.0, 1); Serial.println(F(" kOhm"));
    }
  }
  if (micsState == RUNNING) {
    coRatio  = r0Red > 0 ? rRed / r0Red : NAN;
  }
}
const char *micsStateName() {
  switch (micsState) { case WARMING: return "warmup"; case BASELINE: return "baseline"; case RUNNING: return "ok"; default: return "none"; }
}

uint32_t absHumidity(float t, float rh) {             // mg/m^3, for SGP30 humidity compensation
  const float a = 216.7f * ((rh / 100.0f) * 6.112f * exp((17.62f * t) / (243.12f + t)) / (273.15f + t));
  return (uint32_t)(1000.0f * a);
}
void sgpStart() {
  if (!okSGP) return;
  sgp.IAQinit();
  if (SGP_BASE_VALID) sgp.setIAQBaseline(SGP_BASE_ECO2, SGP_BASE_TVOC);
}

// ---------- WiFi + MQTT (never blocks the alarms for long) ----------
unsigned long lastNetTry = 0, lastPublish = 0;
bool netWasUp = false;

String num(float v, int d) { return isnan(v) ? String("null") : String(v, d); }
String b(bool v) { return v ? "true" : "false"; }

void publishStatus(const char *s) {
  if (mqtt.connected()) mqtt.publish(topicStatus.c_str(), s, true);
}

void publishData() {
  if (!mqtt.connected()) return;
  long sinceMotion = lastMotion ? (long)((millis() - lastMotion) / 1000UL) : -1;
  String j = "{";
  j += "\"up\":" + String(millis() / 1000UL);
  j += ",\"power\":\"" + String(systemOn ? "on" : "standby") + "\"";
  j += ",\"t\":" + num(tempC, 1);
  j += ",\"rh\":" + num(hum, 1);
  j += ",\"tvoc\":" + String(tvoc);
  j += ",\"eco2\":" + String(eco2);
  j += ",\"co\":" + num(coRatio, 2);
  j += ",\"mics\":\"" + String(micsStateName()) + "\"";
  j += ",\"motion\":" + b(actOn);
  j += ",\"last_motion_s\":" + String(sinceMotion);
  j += ",\"alarm\":{\"gas\":" + b(gasOn) + ",\"cold\":" + b(coldOn) + ",\"air\":" + b(airOn) + ",\"inactive\":" + b(inactiveOn) + "}";
  j += ",\"paused\":" + b(paused && alarmMask());
  j += ",\"rssi\":" + String(WiFi.RSSI());
  j += "}";
  bool ok = mqtt.publish(topicData.c_str(), j.c_str(), true);   // retained: new visitors see it at once
  Serial.print(ok ? F("MQTT > ") : F("MQTT publish FAILED > ")); Serial.println(j);
}

void netService(unsigned long now) {
  bool wifiUp = WiFi.status() == WL_CONNECTED;
  if (wifiUp && mqtt.connected()) { mqtt.loop(); netWasUp = true; return; }
  if (netWasUp) { Serial.println(F(">> network lost - alarms keep working, retrying in the background")); netWasUp = false; }
  if (lastNetTry && now - lastNetTry < NET_RETRY_MS) return;
  lastNetTry = now;

  if (!wifiUp) {
    Serial.print(F(">> WiFi: connecting to ")); Serial.println(SECRET_SSID);
    WiFi.begin(SECRET_SSID, SECRET_PASS);              // blocks a few seconds at most
    if (WiFi.status() != WL_CONNECTED) { Serial.println(F(">> WiFi failed, retry in 30 s")); return; }
    Serial.print(F(">> WiFi OK, IP ")); Serial.println(WiFi.localIP());
  }
  Serial.print(F(">> MQTT: connecting to ")); Serial.println(MQTT_HOST);
  // last will: the broker publishes "offline" on .../status if the box disappears
  if (mqtt.connect(clientId.c_str(), NULL, NULL, topicStatus.c_str(), 1, true, "offline")) {
    Serial.print(F(">> MQTT OK, topic ")); Serial.println(topicData);
    publishStatus(systemOn ? "online" : "standby");
    publishData();
    lastPublish = now;
    netWasUp = true;
  } else {
    Serial.print(F(">> MQTT failed, state ")); Serial.println(mqtt.state());
  }
}

// ---------- soft power ----------
void powerOff() {
  systemOn = false;
  gasOn = coldOn = airOn = actOn = inactiveOn = false; paused = false; lastMask = 0; lastMotion = 0;
  noTone(BUZZER);
  tone(BUZZER, 4000, 150); delay(200); tone(BUZZER, 2500, 300); delay(350);    // falling "bye"
  for (int v = 255; v >= 0; v -= 15) { analogWrite(LED_GAS, v * MAX_GAS / 255); analogWrite(LED_ACT, v * MAX_ACT / 255);
                                       analogWrite(LED_COLD, v * MAX_COLD / 255); analogWrite(LED_AIR, v * MAX_AIR / 255); delay(25); }
  allLeds(false);
  if (okMICS) ioe.output(MICS_HEATER_EN, HIGH);       // heater off
  digitalWrite(SHDN_PIN, LOW);                        // 5 V booster off (if wired)
  publishStatus("standby");
  publishData();
  Serial.println(F("\n>> STANDBY. Hold the button 3 s to turn on."));
}
void powerOn() {
  systemOn = true;
  digitalWrite(SHDN_PIN, HIGH);
  delay(50);
  micsStart();
  sgpStart();
  tone(BUZZER, 2500, 150); delay(200); tone(BUZZER, 4000, 300); delay(350);    // rising "hello"
  const int pins[4] = {LED_GAS, LED_ACT, LED_COLD, LED_AIR};
  const int maxs[4] = {MAX_GAS, MAX_ACT, MAX_COLD, MAX_AIR};
  for (int i = 0; i < 4; i++) { analogWrite(pins[i], maxs[i]); delay(150); analogWrite(pins[i], 0); }
  paused = false; lastMask = 0; lastMotion = 0; onSince = millis();
  publishStatus("online");
  Serial.println(F("\n>> ON. MICS warming up."));
}

// ---------- button: short press = pause, hold = standby / on ----------
int btnStable = LOW, btnLast = LOW; unsigned long btnChange = 0, btnDownAt = 0; bool longDone = false;
void checkButton(unsigned long now) {
  int r = digitalRead(BUTTON);
  if (r != btnLast) { btnChange = now; btnLast = r; }
  if (now - btnChange > 30 && r != btnStable) {
    btnStable = r;
    if (btnStable == HIGH) {
      btnDownAt = now; longDone = false;
      if (systemOn) {
        noTone(BUZZER);
        if (inactiveOn) {                              // check-in: the person is OK
          inactiveOn = false; onSince = now;
          Serial.println(F(">> button: no-movement alarm cleared"));
        }
        if (alarmMask()) { paused = true; Serial.println(F(">> button: alarm sound paused")); }
      }
    }
  }
  if (btnStable == HIGH && !longDone && now - btnDownAt >= POWER_HOLD_MS) {
    longDone = true;
    if (systemOn) powerOff(); else powerOn();
  }
}

// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}
  pinMode(PIR_PIN, INPUT); pinMode(BUTTON, INPUT); pinMode(BUZZER, OUTPUT);
  pinMode(SHDN_PIN, OUTPUT); digitalWrite(SHDN_PIN, HIGH);
  pinMode(LED_GAS, OUTPUT); pinMode(LED_ACT, OUTPUT); pinMode(LED_COLD, OUTPUT); pinMode(LED_AIR, OUTPUT);
  allLeds(false);
  Wire.begin();
  dht.begin();

  Serial.println(F("\n=== CASA0016 Home Safety Monitor ==="));
  Serial.print(F("mode: ")); Serial.println(DEMO_MODE ? F("DEMO thresholds") : F("real thresholds"));
  okSGP = sgp.begin();
  okMICS = ioe.initialise();
  if (okMICS) {
    ioe.setMode(MICS_VREF, IOExpander::PIN_ADC); ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
    ioe.setMode(MICS_HEATER_EN, IOExpander::PIN_OUT);
  }
  micsStart();
  sgpStart();
  Serial.print(F("SGP30 ")); Serial.print(okSGP ? F("OK") : F("NOT found"));
  Serial.print(F(" | MICS6814 ")); Serial.println(okMICS ? F("OK") : F("NOT found"));

  // hello: LED walk + rising tone
  const int pins[4] = {LED_GAS, LED_ACT, LED_COLD, LED_AIR};
  const int maxs[4] = {MAX_GAS, MAX_ACT, MAX_COLD, MAX_AIR};
  for (int i = 0; i < 4; i++) { analogWrite(pins[i], maxs[i]); delay(200); analogWrite(pins[i], 0); }
  tone(BUZZER, 2500, 120); delay(160); tone(BUZZER, 4000, 200); delay(250);
  onSince = millis();

  if (WiFi.status() == WL_NO_MODULE) Serial.println(F("WiFi module not found - running offline"));
  byte mac[6]; WiFi.macAddress(mac);
  char id[40]; snprintf(id, sizeof(id), "casa0016-dachshund-%02X%02X%02X", mac[2], mac[1], mac[0]);
  clientId = id;
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setBufferSize(512);
  mqtt.setSocketTimeout(5);
  mqtt.setKeepAlive(30);
}

unsigned long tSgp = 0, tDht = 0, tPrint = 0, lastEvent = 0;
uint8_t lastState = 0xFF;

void loop() {
  unsigned long now = millis();
  checkButton(now);
  if (WiFi.status() != WL_NO_MODULE) netService(now);

  if (!systemOn) {                                    // standby: button + network only
    if (now - lastPublish >= 60000UL) { lastPublish = now; publishData(); }
    delay(10);
    return;
  }

  if (now - tDht >= 2500) {
    tDht = now;
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) { tempC = t + TEMP_OFFSET_C; hum = constrain(h + HUM_OFFSET_PCT, 0, 100); }
  }
  if (now - tSgp >= 1000) {                           // SGP30 needs one read per second
    tSgp = now;
    if (okSGP) {
      if (!isnan(tempC)) sgp.setHumidity(absHumidity(tempC, hum));
      if (sgp.IAQmeasure()) { tvoc = sgp.TVOC; eco2 = sgp.eCO2; }
    }
    micsUpdate(now);
  }

  motionNow = digitalRead(PIR_PIN) == HIGH;
  evaluate(now);
  handleAlarm(now);

  // publish every PUBLISH_EVERY_MS, or straight away when an alarm / activity changes
  uint8_t state = alarmMask() | (actOn ? 8 : 0) | ((paused && alarmMask()) ? 16 : 0);
  bool changed = state != lastState && now - lastEvent > 1000;
  if (changed || now - lastPublish >= PUBLISH_EVERY_MS) {
    if (changed) { lastEvent = now; lastState = state; }
    lastPublish = now;
    publishData();
  }

  if (now - tPrint >= 5000 && !mqtt.connected()) {   // offline: still show readings on the Serial Monitor
    tPrint = now;
    Serial.print(F("[offline] T ")); Serial.print(num(tempC, 1)); Serial.print(F("  TVOC ")); Serial.print(tvoc);
    Serial.print(F("  eCO2 ")); Serial.print(eco2); Serial.print(F("  CO ")); Serial.print(num(coRatio, 2));
    Serial.print(F("  MICS ")); Serial.println(micsStateName());
  }
}
