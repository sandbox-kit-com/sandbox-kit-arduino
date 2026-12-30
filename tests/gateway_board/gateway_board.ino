// A gateway on a real board (test_gateway_board.py). The children are made up: no radio is needed. begin <url>, go.
#include <SandboxKitGateway.h>
#include <WiFi.h>

static WiFiClient client;
static SandboxKitDevice device(client);
static SandboxKitGateway gateway(device);
static bool begun = false;

void setup() {
  Serial.begin(115200);
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 200 && WiFi.status() != WL_CONNECTED; i++) delay(50);
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect(true);
  }
  device.onHello([](const String &name) { Serial.printf("HELLO %s\n", name.c_str()); });
  device.onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s %s\n", e.status, e.code.c_str(), e.message.c_str()); });
}

static void go() {
  const uint32_t before = ESP.getFreeHeap();
  for (int i = 0; i < 30; i++) {
    char id[16];
    snprintf(id, sizeof id, "c8:1f:%02d", i);
    gateway.child(id, "ble-thermo").send("room", "temperature", 20 + i / 10.0);
  }
  Serial.printf("CHILDREN %u bytes each=%u\n", (unsigned)gateway.count(), (unsigned)((before - ESP.getFreeHeap()) / 30));
  gateway.child("c8:1f:07").onCommand("beep", [](JsonObjectConst args, JsonObject result) {
    result["beeped"] = args["ms"];
    Serial.printf("BEEP %d\n", args["ms"].as<int>());
    return true;
  });
  device.active();
}

void loop() {
  static uint32_t said = 0;
  if (!begun && millis() - said > 1000) {
    said = millis();
    Serial.println("READY");
  }
  device.loop();
  static uint32_t heard = 0;
  if (gateway.count() && millis() - heard > 10000) {  // as a sensor that says something every 10 s
    heard = millis();
    gateway.child("c8:1f:07").heard();
  }
  if (Serial.available()) {
    const String line = Serial.readStringUntil('\n');
    if (line.startsWith("begin ")) begun = device.begin(line.substring(6));
    if (line.startsWith("go")) go();
  }
}
