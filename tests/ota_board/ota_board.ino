// Firmware that is replaced over the network (test_ota_board.py). The first one is written by cable and
// told on the serial port where to go; those that follow find it in Preferences. variant.h, written by
// the test, makes each of them another version, some of them broken.
#if __has_include("variant.h")
#include "variant.h"
#else
#define VERSION "1.0.0"
#endif
#ifndef SAYS
#define SAYS VERSION
#endif
#define SANDBOX_KIT_TRIAL_MS 60000

#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <SandboxKitOta.h>

static String url, key, ca;
static uint32_t longest = 0;

static void join() {
  WiFi.mode(WIFI_STA);
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
#ifdef WIFI_SSID
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);  // the board remembers them
#else
    WiFi.begin();
#endif
    for (int i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(100);
    if (WiFi.status() != WL_CONNECTED) Serial.printf("WIFI %d\n", (int)WiFi.status());
  }
}

static SandboxKitDevice *device = nullptr;
static SandboxKitOta *ota = nullptr;

void setup() {
  Serial.begin(115200);
  Serial.printf("\nBOOT %s\n", VERSION);
#ifdef BROKEN_HANG
  for (;;) delay(1000);  // as when the Wi-Fi is never there
#endif
#ifdef BROKEN_CRASH
  delay(500);
  abort();
#endif
  Preferences p;
  p.begin("otatest", false);
  url = p.getString("url", "");
  key = p.getString("key", "");
  ca = p.getString("ca", "");
  p.end();
  join();
  if (url.length()) {
    Client *client;
    if (url.startsWith("https")) {
      auto *tls = new WiFiClientSecure();
      tls->setCACert(ca.c_str());
      client = tls;
    } else {
      client = new WiFiClient();
    }
    device = new SandboxKitDevice(*client);
    ota = new SandboxKitOta(*device, key.c_str());
    device->setFirmwareVersion(SAYS);
    device->onHello([](const String &name) { Serial.printf("HELLO %s trial=%d\n", name.c_str(), ota->onTrial()); });
    device->onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s %s\n", e.status, e.code.c_str(), e.message.c_str()); });
    ota->onProgress([](size_t done, size_t total) {
      static size_t said = 0;
      const size_t part = done * 10 / total;
      if (part != said) Serial.printf("PROGRESS %u0 heap=%u\n", (unsigned)part, (unsigned)ESP.getFreeHeap());
      said = part;
    });
    ota->onRestart([]() { Serial.printf("RESTARTING longest=%u stack=%u\n", (unsigned)longest, (unsigned)uxTaskGetStackHighWaterMark(nullptr)); });
    Serial.printf("OTA %d\n", ota->begin());
    device->begin(url);
  }
  Serial.println("READY");
}

void loop() {
  if (device) {
    const uint32_t t = millis();
    device->loop();
    if (ota->busy() && millis() - t > longest) longest = millis() - t;
  }
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  const int space = line.indexOf(' ');
  if (line == "poke" && device) device->active();  // sync now, and stay quick to answer
  if (line == "?") Serial.println("READY");
  if (line == "restart") ESP.restart();
  if (space < 0) return;
  String value = line.substring(space + 1);
  value.replace('|', '\n');
  Preferences p;
  p.begin("otatest", false);
  p.putString(line.substring(0, space).c_str(), value);
  p.end();
  Serial.printf("SET %s %u\n", line.substring(0, space).c_str(), (unsigned)value.length());
}
