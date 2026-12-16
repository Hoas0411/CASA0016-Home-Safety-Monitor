/*
  Test 09 - WiFi + MQTT

  No sensors needed. It joins the WiFi, connects to the HiveMQ broker and sends
  a made-up reading every 5 s, on the same topic the real device uses.
  So if this works, the website should show these numbers.

  Every 4th message pretends the room is cold, so you can see the website
  switch between "safe" and "warning".

  Put your WiFi name and password in arduino_secrets.h first.
  The MKR only does 2.4 GHz WiFi, and it can't log in to eduroam -
  a phone hotspot set to 2.4 GHz is the easiest.
*/

#include "src/WiFiNINA/WiFiNINA.h"
#include "src/PubSubClient.h"
#include "arduino_secrets.h"

#define MQTT_HOST "broker.hivemq.com"
#define MQTT_PORT 1883
#define TOPIC_DATA "casa0016/hoas0411/home-safety/data"
#define TOPIC_STATUS "casa0016/hoas0411/home-safety/status"

WiFiClient wifi;
PubSubClient mqtt(wifi);
int count = 0;

void connectWiFi() {
  Serial.print("WiFi: connecting to ");
  Serial.println(SECRET_SSID);
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.begin(SECRET_SSID, SECRET_PASS);
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("  failed, trying again in 5 s (check the name / password / 2.4 GHz)");
      delay(5000);
    }
  }
  Serial.print("WiFi OK, IP ");
  Serial.print(WiFi.localIP());
  Serial.print(", signal ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm");
}

void connectMQTT() {
  while (!mqtt.connected()) {
    Serial.print("MQTT: connecting to ");
    Serial.println(MQTT_HOST);
    // the last bit is the "last will": if the board disappears, the broker
    // posts "offline" for us, so the website knows
    if (mqtt.connect("casa0016-t09-test", NULL, NULL, TOPIC_STATUS, 1, true, "offline")) {
      Serial.println("MQTT OK");
      mqtt.publish(TOPIC_STATUS, "online", true);
    } else {
      Serial.print("  failed, error ");
      Serial.print(mqtt.state());
      Serial.println(" - trying again in 5 s");
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("=== Test 09: WiFi + MQTT ===");

  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("WiFi chip not found - is this really the MKR WiFi 1010?");
    while (true) {
      delay(1000);
    }
  }

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setBufferSize(512);   // the default 256 bytes is a bit tight for our message
  connectWiFi();
  connectMQTT();
}

void loop() {
  // if anything dropped, just reconnect
  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  if (!mqtt.connected()) connectMQTT();
  mqtt.loop();

  static unsigned long lastSend = 0;
  if (millis() - lastSend >= 5000) {
    lastSend = millis();
    count++;

    // fake numbers, with a little wobble so you can see them change on the website
    float temp = 21.0 + random(0, 20) / 10.0;
    bool cold = false;
    if (count % 4 == 0) {
      temp = 16.5;
      cold = true;
    }
    int tvoc = random(20, 120);
    int eco2 = random(420, 700);

    String msg = "{";
    msg += "\"up\":" + String(millis() / 1000);
    msg += ",\"power\":\"on\"";
    msg += ",\"t\":" + String(temp, 1);
    msg += ",\"rh\":45.0";
    msg += ",\"tvoc\":" + String(tvoc);
    msg += ",\"eco2\":" + String(eco2);
    msg += ",\"co\":0.98,\"mics\":\"ok\"";
    msg += ",\"motion\":false,\"last_motion_s\":" + String(count * 5);
    msg += ",\"alarm\":{\"gas\":false,\"cold\":";
    if (cold) msg += "true"; else msg += "false";
    msg += ",\"air\":false},\"paused\":false";
    msg += ",\"rssi\":" + String(WiFi.RSSI());
    msg += ",\"test\":true}";

    if (mqtt.publish(TOPIC_DATA, msg.c_str(), true)) {
      Serial.print("sent #");
      Serial.print(count);
      Serial.print(": ");
      Serial.println(msg);
    } else {
      Serial.println("send failed");
    }
  }
}
