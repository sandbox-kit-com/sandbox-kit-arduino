// The Lamp example for CH32V boards with Ethernet (CH32V203RB, V307, V407; ArduinoCore-CH32RV).
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and a channel "room" in it.
// 2. Fill in WORKSPACE and LED_PIN and upload.
// 3. The board appears under Devices. Set {"led": "on"} in its State tab.
//
// build_opt.h beside this file turns off a part of ArduinoJson that does not compile with
// ArduinoCore-CH32RV 0.36.

#include <Network.h>
#include <SandboxKitIoT.h>

const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";
const int LED_PIN = PA0;

NetworkClient client;
SandboxKitDevice device(client);

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);

  ETH.begin();
  while (!ETH.hasIP()) delay(50);

  // The state asked for on the screen. Do it, then report what it became.
  device.onDesired([](JsonObjectConst state) {
    const bool on = state["led"] == "on";
    digitalWrite(LED_PIN, on ? HIGH : LOW);
    device.report("led", on ? "on" : "off");
  });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });

  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() {
  device.loop();

  static uint32_t last = 0;
  if (millis() - last >= 10000) {
    last = millis();
    device.send("room", "uptime_s", millis() / 1000);
  }
}
