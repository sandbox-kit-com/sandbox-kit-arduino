// The smallest start: send a value, see it on a chart. No hello, no instructions.
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and a channel "room" in it.
// 2. Fill in the three values below and upload.

#include <WiFi.h>
#include <SandboxKitIoT.h>

const char *WIFI_SSID = "your-ssid";
const char *WIFI_PASSWORD = "your-password";
const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";

WiFiClient client;
SandboxKitSender sender(client);

void setup() {
  Serial.begin(115200);
  // The first try sometimes fails: start over when it takes more than 10 seconds.
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(100);
  }
  sender.begin(WORKSPACE);
}

void loop() {
  static bool busy = false;
  const bool now = sender.loop();
  if (busy && !now) Serial.println(sender.status() == 200 ? "taken" : "not taken: " + String(sender.status()));
  busy = now;

  static uint32_t last = 0;
  if (millis() - last >= 10000) {
    last = millis();
    busy = sender.send("room", "uptime_s", millis() / 1000);
  }
}
