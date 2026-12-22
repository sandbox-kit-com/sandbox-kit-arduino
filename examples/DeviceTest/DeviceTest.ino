// A lamp that is easy to test. test_device.py, beside this file, writes it to a board, asks things of
// it through IoT Sandbox Kit, and checks what the board did. How and why: "Testing real hardware" at
// https://iot.sandbox-kit.com/docs/test.html
//
// Four things make it easy to test:
//   - it reports what the pin really is, not what it was told
//   - a command "selftest" checks the wiring on the board itself
//   - a command "restart" lets the test see how it comes back
//   - it says its name when it gets a "?" on the serial port

#include <WiFi.h>
#include <SandboxKitIoT.h>

// The test gives these when it builds (build_config.toml). By hand, fill them in here.
#ifndef WIFI_SSID
#define WIFI_SSID "your-ssid"
#define WIFI_PASSWORD "your-password"
#endif
#ifndef WORKSPACE
#define WORKSPACE "http://iot.sandbox-kit.com/v1/w/<ID>"
#endif

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif
#define LED_PIN LED_BUILTIN
// The pin that sees the LED pin. The same pin shows that the output works; a wire to another pin
// (define SENSE_PIN as that one) shows that the wire is there too.
#ifndef SENSE_PIN
#define SENSE_PIN LED_PIN
#endif

WiFiClient client;
SandboxKitDevice device(client);
bool restartAsked = false;

int sense(int level) {
  digitalWrite(LED_PIN, level);
  delay(2);
  return digitalRead(SENSE_PIN);
}

void setup() {
  Serial.begin(115200);
  Serial.println("BOOT");
  pinMode(LED_PIN, OUTPUT);  // on ESP32 its level can be read back as well
  if (SENSE_PIN != LED_PIN) pinMode(SENSE_PIN, INPUT_PULLDOWN);

  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(100);
  }

  device.onDesired([](JsonObjectConst state) {
    if (state["led"].isNull()) return;
    const char *led = sense(state["led"] == "on" ? HIGH : LOW) == HIGH ? "on" : "off";
    Serial.printf("LED %s\n", led);
    device.report("led", led);
  });

  device.onCommand("selftest", [](JsonObjectConst args, JsonObject result) {
    const int before = digitalRead(LED_PIN);
    const int high = sense(HIGH), low = sense(LOW);
    digitalWrite(LED_PIN, before);
    result["high"] = high;
    result["low"] = low;
    result["free_heap"] = ESP.getFreeHeap();
    return high == HIGH && low == LOW;  // false: the command counts as failed
  });

  device.onCommand("restart", [](JsonObjectConst args, JsonObject result) {
    restartAsked = true;  // not here: the answer has to go out first
    return true;
  });

  device.onHello([](const String &name) { Serial.println("I am " + name); });
  device.onError([](const SandboxKitError &e) { Serial.println("ERROR " + e.code + ": " + e.message); });
  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() {
  device.loop();

  static uint32_t last = 0;
  if (last == 0 || millis() - last >= 5000) {
    last = millis();
    device.send("room", "uptime_s", millis() / 1000);
  }
  // The test asks for the name: the board starts once, but every test needs to know it.
  if (Serial.read() == '?' && device.name().length() > 0) Serial.println("I am " + device.name());
  if (restartAsked) {
    device.flush();
    ESP.restart();
  }
}
