// A device against a real server. The test gives the workspace's API URL and operates the device.
#include <SandboxKitIoT.h>
#include <WiFi.h>

static WiFiClient client;
static SandboxKitDevice device(client);

void setup() {
  Serial.begin(115200);
  Serial.println("URL?");
  while (!Serial.available()) delay(5);
  String url = Serial.readStringUntil('\n');
  url.trim();
  const int space = url.indexOf(' ');
  device.setHardwareId(url.substring(space + 1));
  device.setHardware("host");
  device.onHello([](const String &name) { Serial.printf("HELLO %s %s\n", name.c_str(), device.authentication().c_str()); });
  device.onDesired([](JsonObjectConst value) {
    if (value["led"].isNull()) return;
    Serial.printf("LED %s\n", value["led"].as<const char *>());
    device.report("led", value["led"].as<const char *>());
  });
  device.onCommand("beep", [](JsonObjectConst args, JsonObject result) {
    Serial.printf("BEEP %d\n", args["ms"].as<int>());
    result["beeped"] = args["ms"];
    return true;
  });
  device.onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
  Serial.printf("BEGIN %d\n", (int)device.begin(url.substring(0, space)));
  device.send("room", "temperature", 21.5);
}

void loop() {
  device.loop();
  delay(1);
}
