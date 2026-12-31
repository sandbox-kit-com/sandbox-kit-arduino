// The Ota example for CH32V boards with Ethernet (CH32V203RB, V307, V407; ArduinoCore-CH32RV 1.1):
// firmware that replaces itself over the network. Why it is done this way: "OTA" at
// https://iot.sandbox-kit.com/docs/ota.html
//
// 1. Tools > Remote Update: On, now and for every new firmware. It puts a small loader before the
//    sketch, which goes back to the firmware before when the new one does not work.
// 2. Make a workspace at https://iot.sandbox-kit.com/, fill in WORKSPACE, PUBLIC_KEY (on the
//    Deployments screen) and LED_PIN, and upload by cable.
// 3. Raise VERSION, change BLINK_MS so that you can see the difference, and use
//    "Sketch > Export Compiled Binary".
// 4. Add OtaEthernet.ino.bin on the Deployments screen: version = VERSION, hardware = the model of
//    the board as shown under Devices. Deploy it to your board.
//
// Then try it with firmware that cannot work: put "for (;;) delay(1000);" at the top of setup(), and
// see the board come back after 3 minutes, and why on the screen.
//
// build_opt.h beside this file turns off a part of ArduinoJson that does not compile with
// ArduinoCore-CH32RV 1.1.

#include <Network.h>
#include <SandboxKitOta.h>

const char *VERSION = "1.0.0";  // raise it for every new firmware
const uint32_t BLINK_MS = 1000;

const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";
const char *PUBLIC_KEY = "<the public key on the Deployments screen>";
const int LED_PIN = PA0;

NetworkClient client;
SandboxKitDevice device(client);
SandboxKitOta ota(device, PUBLIC_KEY);

void setup() {
  Serial.begin(115200);
  Serial.printf("\nThis is %s\n", VERSION);
  pinMode(LED_PIN, OUTPUT);

  ETH.begin();
  while (!ETH.hasIP()) delay(50);

  device.setFirmwareVersion(VERSION);
  device.onHello([](const String &name) { Serial.println("I am " + name + (ota.onTrial() ? ", on trial" : "")); });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });
  ota.onStart([](const String &version) {
    Serial.println("Update to " + version);
    return true;  // false: not now. It is asked again.
  });
  ota.onRestart([]() { digitalWrite(LED_PIN, LOW); });  // leave everything in a safe state

  if (!ota.begin()) Serial.println("Turn on Tools > Remote Update, and check VERSION");  // before device.begin()
  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() {
  device.loop();  // does the updates too
  digitalWrite(LED_PIN, millis() / BLINK_MS % 2);
}
