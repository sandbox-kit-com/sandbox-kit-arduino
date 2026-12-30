// SandboxKitGateway on a PC: two children, against the server in test_gateway.py. One word a line.
#include <SandboxKitGateway.h>
#include <WiFi.h>

static WiFiClient client;
static SandboxKitDevice device(client);
static SandboxKitGateway gateway(device);
static uint32_t ahead = 0;
static uint32_t clockOf() { return millis() + ahead; }

void setup() {
  Serial.begin(115200);
  while (!Serial.available()) {
    Serial.println("PORT?");
    delay(200);
  }
  const String port = Serial.readStringUntil('\n');
  device.setClock(clockOf);
  device.setHardwareId("aa:01");
  device.onHello([](const String &) { Serial.println("HELLO"); });
  device.onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
  SandboxKitChild &one = gateway.child("a1", "thermo");
  one.onDesired([](JsonObjectConst state) {
    Serial.printf("DESIRED %s\n", state["led"].as<const char *>());
    gateway.child("a1").report("led", state["led"].as<const char *>());
  });
  one.onCommand("beep", [](JsonObjectConst args, JsonObject result) {
    result["beeped"] = args["ms"];
    Serial.println("BEEP");
    return true;
  });
  one.onError([](const SandboxKitError &e) { Serial.printf("CHILD %s\n", e.code.c_str()); });
  Serial.printf("SAME %d\n", &one == &gateway.child("a1"));
  one.send("cold", "t", 4);
  gateway.child("b2").send("cold", "t", 5);
  gateway.child("b2").event("button.pressed");
  device.begin("http://127.0.0.1:" + port + "/v1/w/w1");
}

void loop() {
  device.loop();
  if (Serial.available()) {
    const String word = Serial.readStringUntil('\n');
    if (word == "quiet") {  // two minutes later, the device has a value and the children were not heard
      ahead += 120000;
      device.send("room", "n", 1);
    } else if (word == "heard") {
      gateway.child("b2").heard();
      ahead += 120000;  // the next sync came late: still named once
      device.send("room", "n", 2);
    } else if (word == "log") {
      gateway.child("a1").log("hi");
    }
  }
  delay(1);
}
