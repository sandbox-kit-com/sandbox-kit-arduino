// A lamp of IoT Sandbox Kit: turn it on from the management screen, and watch a value on a chart.
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and a channel "room" in it.
// 2. Fill in the three values below and upload.
// 3. The board appears under Devices. Set {"led": "on"} in its State tab.

#include <WiFi.h>
#include <SandboxKitIoT.h>

const char *WIFI_SSID = "your-ssid";
const char *WIFI_PASSWORD = "your-password";
const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

// http:// is light and fine for values that are no secret. For https://, use WiFiClientSecure
// (see "http:// or https://" in the README).
WiFiClient client;
SandboxKitDevice device(client);

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);

  // The first try sometimes fails: start over when it takes more than 10 seconds.
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(100);
  }

  // The state asked for on the screen. Do it, then report what it became.
  device.onDesired([](JsonObjectConst state) {
    const bool on = state["led"] == "on";
    digitalWrite(LED_BUILTIN, on ? HIGH : LOW);
    device.report("led", on ? "on" : "off");
  });

  // Something to do once. What goes into result comes back to the screen.
  device.onCommand("blink", [](JsonObjectConst args, JsonObject result) {
    const int times = args["times"] | 3;
    for (int i = 0; i < times; i++) {
      digitalWrite(LED_BUILTIN, HIGH);
      delay(100);
      digitalWrite(LED_BUILTIN, LOW);
      delay(100);
    }
    result["times"] = times;
    return true;
  });

  device.onHello([](const String &name) { Serial.println("I am " + name); });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });

  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() {
  device.loop();  // Call it often. It returns quickly, also while it waits for instructions.

  static uint32_t last = 0;
  if (millis() - last >= 10000) {
    last = millis();
    device.send("room", "uptime_s", millis() / 1000);
  }
}
