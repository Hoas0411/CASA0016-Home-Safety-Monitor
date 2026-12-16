/*
  Test 08 - calibration

  Works out the numbers the main program needs and prints them as a block
  you can paste straight into config.h.

  - MICS6814: heat it for 10 min, then average 5 min of clean air -> R0 of the RED (CO) channel
            (OX and NH3 are still printed every 10 s, but the main program doesn't use them)
  - SGP30: it learns its own baseline, but only after about 12 h running.
           So leave this on overnight and copy the LAST block it prints.
  - DHT22: only if you have a proper thermometer. Type its reading into the
           Serial Monitor and it works out how far off the DHT22 is.

  How to run it:
  - open a window for a few minutes first, then close it. No cooking, candles,
    perfume or alcohol wipes nearby while it runs.
  - Serial Monitor at 115200, line ending "Newline"
  - things you can type:  t 21.5   (thermometer reading)
                          h 48     (hygrometer reading)
                          p        (print the config block right now)
*/

#include <Wire.h>
#include <SPI.h>
#include "src/Adafruit_SGP30.h"
#include "src/DHT.h"
#include "src/IOExpander.h"

#define DHT_PIN 4

#define MICS_VREF 14
#define MICS_RED 13
#define MICS_NH3 11
#define MICS_OX 12
#define MICS_HEATER 1

#define WARMUP_S 600          // 10 min heater warm-up
#define R0_S 300              // then 5 min of averaging
#define SGP_VALID_S 43200     // 12 h - before that the SGP30 baseline isn't trustworthy
#define PRINT_EVERY_S 600     // print the config block every 10 min

Adafruit_SGP30 sgp;
DHT dht(DHT_PIN, DHT22);
IOExpander ioe(Wire, 0x19);
bool sgpFound = false;
bool micsFound = false;

// DHT22 smoothed readings, plus whatever reference values you type in
float tAvg = NAN;
float hAvg = NAN;
float refT = NAN;
float refH = NAN;

// MICS
int micsState = 0;            // 0 = warming up, 1 = averaging, 2 = done
double sumRed = 0;
double sumOx = 0;
double sumNh3 = 0;
long countR0 = 0;
float r0Red = 0;
float r0Ox = 0;
float r0Nh3 = 0;

// SGP30
int tvoc = 0;
int eco2 = 0;

unsigned long startTime;
String typed = "";

// the breakout has a 56k resistor in series with the sensor
float toOhms(float v, float vref) {
  if (vref - v <= 0.001) return 0;
  return v * 56000.0 / (vref - v);
}

// the SGP30 is more accurate if you tell it the humidity (in mg/m3, hence this formula)
uint32_t absHumidity(float t, float rh) {
  float a = 216.7 * ((rh / 100.0) * 6.112 * exp((17.62 * t) / (243.12 + t)) / (273.15 + t));
  return (uint32_t)(1000.0 * a);
}

unsigned long secondsRunning() {
  return (millis() - startTime) / 1000;
}

void printConfig() {
  // no reference typed in -> leave the offset at 0
  float tOffset = 0;
  float hOffset = 0;
  if (!isnan(refT) && !isnan(tAvg)) tOffset = refT - tAvg;
  if (!isnan(refH) && !isnan(hAvg)) hOffset = refH - hAvg;

  Serial.println();
  Serial.println("// ===== paste into config.h =====");
  Serial.print("// measured after ");
  Serial.print(secondsRunning() / 60);
  Serial.println(" min");

  Serial.print("#define TEMP_OFFSET_C   ");
  Serial.print(tOffset, 2);
  if (isnan(refT)) Serial.print("   // no reference given -> 0");
  Serial.println();

  Serial.print("#define HUM_OFFSET_PCT  ");
  Serial.print(hOffset, 1);
  if (isnan(refH)) Serial.print("   // no reference given -> 0");
  Serial.println();

  if (micsState == 2) {
    Serial.print("#define MICS_R0_RED     ");
    Serial.print(r0Red, 0);
    Serial.println("  // ohm, clean air");
  } else {
    Serial.println("// MICS R0 not ready yet (needs 15 min)");
  }

  uint16_t baseEco2;
  uint16_t baseTvoc;
  if (sgpFound && sgp.getIAQBaseline(&baseEco2, &baseTvoc)) {
    Serial.print("#define SGP_BASE_ECO2   0x");
    Serial.println(baseEco2, HEX);
    Serial.print("#define SGP_BASE_TVOC   0x");
    Serial.println(baseTvoc, HEX);
    if (secondsRunning() >= SGP_VALID_S) {
      Serial.println("#define SGP_BASE_VALID  1  // >= 12 h, OK to use");
    } else {
      Serial.println("#define SGP_BASE_VALID  0  // < 12 h, keep running - do NOT use yet");
    }
  }
  Serial.println("// ================================");
  Serial.println();
}

// reads what you type in the Serial Monitor, one line at a time
void checkSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      typed += c;
      continue;
    }

    typed.trim();
    if (typed.startsWith("t ")) {
      refT = typed.substring(2).toFloat();
      Serial.print(">> reference T = ");
      Serial.println(refT, 1);
    } else if (typed.startsWith("h ")) {
      refH = typed.substring(2).toFloat();
      Serial.print(">> reference RH = ");
      Serial.println(refH, 1);
    } else if (typed == "p") {
      printConfig();
    }
    typed = "";
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  Wire.begin();
  dht.begin();
  sgpFound = sgp.begin();
  micsFound = ioe.initialise();

  if (micsFound) {
    ioe.setMode(MICS_VREF, IOExpander::PIN_ADC);
    ioe.setMode(MICS_RED, IOExpander::PIN_ADC);
    ioe.setMode(MICS_NH3, IOExpander::PIN_ADC);
    ioe.setMode(MICS_OX, IOExpander::PIN_ADC);
    ioe.setMode(MICS_HEATER, IOExpander::PIN_OUT);
    ioe.output(MICS_HEATER, LOW);   // heater on
  }

  Serial.println("=== CASA0016 calibration ===");
  Serial.print("SGP30: ");
  if (sgpFound) Serial.println("OK"); else Serial.println("NOT FOUND");
  Serial.print("MICS6814: ");
  if (micsFound) Serial.println("OK"); else Serial.println("NOT FOUND");
  Serial.println("Keep the air clean. MICS warm-up 10 min, then 5 min R0 averaging.");
  Serial.println("Optional: type  t 21.5  /  h 48  with your thermometer's reading.");
  startTime = millis();
}

unsigned long lastSgp = 0;
unsigned long lastDht = 0;
unsigned long lastLog = 0;
unsigned long lastConfig = 0;

void loop() {
  unsigned long now = millis();
  checkSerial();

  // DHT22 every 2.5 s. Smooth it a lot so one odd reading doesn't matter.
  if (now - lastDht >= 2500) {
    lastDht = now;
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) {
      if (isnan(tAvg)) {
        tAvg = t;
        hAvg = h;
      } else {
        tAvg = tAvg + 0.02 * (t - tAvg);   // each new reading only moves it 2%
        hAvg = hAvg + 0.02 * (h - hAvg);
      }
    }
  }

  // the SGP30 has to be read every second or its baseline learning doesn't work
  if (sgpFound && now - lastSgp >= 1000) {
    lastSgp = now;
    if (!isnan(tAvg)) sgp.setHumidity(absHumidity(tAvg, hAvg));
    if (sgp.IAQmeasure()) {
      tvoc = sgp.TVOC;
      eco2 = sgp.eCO2;
    }
  }

  // MICS: warm up, then average
  float rRed = 0;
  float rOx = 0;
  float rNh3 = 0;
  if (micsFound) {
    float vref = ioe.getAdcVref();
    rRed = toOhms(ioe.inputAsVoltage(MICS_RED), vref);
    rOx = toOhms(ioe.inputAsVoltage(MICS_OX), vref);
    rNh3 = toOhms(ioe.inputAsVoltage(MICS_NH3), vref);

    unsigned long s = secondsRunning();
    if (micsState == 0 && s >= WARMUP_S) {
      micsState = 1;
      Serial.println(">> MICS warm-up done, averaging R0 for 5 min...");
    } else if (micsState == 1) {
      sumRed += rRed;
      sumOx += rOx;
      sumNh3 += rNh3;
      countR0++;
      if (s >= WARMUP_S + R0_S) {
        r0Red = sumRed / countR0;
        r0Ox = sumOx / countR0;
        r0Nh3 = sumNh3 / countR0;
        micsState = 2;
        Serial.println(">> MICS R0 done");
        printConfig();
      }
    }
  }

  // one line of readings every 10 s
  if (now - lastLog >= 10000) {
    lastLog = now;
    unsigned long s = secondsRunning();
    Serial.print(s / 60);
    Serial.print(":");
    if (s % 60 < 10) Serial.print("0");
    Serial.print(s % 60);

    Serial.print("  T ");
    if (isnan(tAvg)) Serial.print("--"); else Serial.print(tAvg, 2);
    Serial.print("  RH ");
    if (isnan(hAvg)) Serial.print("--"); else Serial.print(hAvg, 1);
    Serial.print("  TVOC ");
    Serial.print(tvoc);
    Serial.print("  eCO2 ");
    Serial.print(eco2);

    if (micsFound) {
      Serial.print("  Rred ");
      Serial.print(rRed / 1000.0, 1);
      Serial.print("k Rox ");
      Serial.print(rOx / 1000.0, 1);
      Serial.print("k Rnh3 ");
      Serial.print(rNh3 / 1000.0, 1);
      Serial.print("k");
      if (micsState == 0) {
        Serial.print("  warm-up ");
        Serial.print((long)WARMUP_S - (long)s);
        Serial.print("s");
      } else if (micsState == 1) {
        Serial.print("  averaging R0");
      }
    }
    Serial.println();
  }

  // repeat the config block every 10 min (the last one is the most accurate)
  if (now - lastConfig >= PRINT_EVERY_S * 1000UL) {
    lastConfig = now;
    if (secondsRunning() > 60) printConfig();
  }

  delay(200);
}
