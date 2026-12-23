// Firmware that replaces itself over the network. It is written by cable once; from then on you deploy
// new versions on the management screen. Why it is done this way: "OTA" at
// https://iot.sandbox-kit.com/docs/ota.html
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and fill in WORKSPACE and PUBLIC_KEY (on the
//    Deployments screen).
// 2. Fill in the Wi-Fi, and upload by cable. The board remembers the Wi-Fi.
// 3. EMPTY the Wi-Fi again. Raise VERSION, change BLINK_MS so that you can see the difference, and use
//    "Sketch > Export Compiled Binary".
// 4. Add Ota.ino.bin (not "merged" or "bootloader") on the Deployments screen: version = VERSION,
//    hardware = the model of the board as shown under Devices, for example esp32. Deploy it to your board.
//
// Then try it with firmware that cannot work: put "for (;;) delay(1000);" at the top of setup(), and
// see the board come back after 3 minutes, and why on the screen.

#include <WiFi.h>
#include <SandboxKitOta.h>

const char *VERSION = "1.0.0";  // raise it for every new firmware
const uint32_t BLINK_MS = 1000;

const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";
const char *PUBLIC_KEY = "<the public key on the Deployments screen>";

// Only for the first upload by cable. Firmware you deploy is a file on a server: no password in it.
const char *WIFI_SSID = "";
const char *WIFI_PASSWORD = "";

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

WiFiClient client;
SandboxKitDevice device(client);
SandboxKitOta ota(device, PUBLIC_KEY);

void setup() {
  Serial.begin(115200);
  Serial.printf("\nThis is %s\n", VERSION);
  pinMode(LED_BUILTIN, OUTPUT);

  // The first try sometimes fails: start over when it takes more than 10 seconds.
  WiFi.mode(WIFI_STA);
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();  // the board still remembers it
    if (strlen(WIFI_SSID)) WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    else WiFi.begin();  // the one the board remembers
    for (int i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(100);
  }

  device.setFirmwareVersion(VERSION);
  device.onHello([](const String &name) { Serial.println("I am " + name + (ota.onTrial() ? ", on trial" : "")); });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });

  ota.onStart([](const String &version) {
    Serial.println("Update to " + version);
    return true;  // false: not now (the battery is low, someone is using it...). It is asked again.
  });
  ota.onProgress([](size_t done, size_t total) {
    static size_t said = 0;
    if (done < said) said = 0;
    if (done - said < total / 10 && done != total) return;
    said = done;
    Serial.printf("%u %%\n", (unsigned)(done * 100 / total));
  });
  ota.onRestart([]() { digitalWrite(LED_BUILTIN, LOW); });  // leave everything in a safe state

  if (!ota.begin()) Serial.println("This board cannot be updated, or VERSION is empty");  // before device.begin()
  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() {
  device.loop();  // does the updates too
  digitalWrite(LED_BUILTIN, millis() / BLINK_MS % 2);
}
