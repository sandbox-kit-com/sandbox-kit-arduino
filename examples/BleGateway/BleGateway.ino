// A gateway: hears thermometers that only speak Bluetooth (BLE), and sends for them. ESP32 with Wi-Fi and BLE.
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and a channel "room" in it.
// 2. Fill in the values below. Bluetooth is large: choose Tools > Partition Scheme > Huge APP, then upload.
// 3. The board appears under Devices. On its profile, set the communication to "gateway".
// 4. The Serial Monitor shows the address of each BTHome thermometer near. Put yours into SENSORS, and
//    upload again: each one appears as a device of its own.
//
// No thermometer? Upload the example BleSensor to a second ESP32.

#include <BLEDevice.h>
#include <WiFi.h>
#include <SandboxKitGateway.h>
#include "Bthome.h"

const char *WIFI_SSID = "your-ssid";
const char *WIFI_PASSWORD = "your-password";
const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";

// Only these are sent. Those of the neighbours can be heard too, and what they say is not yours.
const char *SENSORS[] = {
  "00:00:00:00:00:00",
};

WiFiClient client;
SandboxKitDevice device(client);
SandboxKitGateway gateway(device);

struct Heard {
  char address[18];
  Reading reading;
};
QueueHandle_t heard;

// Called on the task of Bluetooth: only hand it over. The library is used from loop().
class Ear : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice said) override {
    for (int i = 0; i < said.getServiceDataUUIDCount(); i++) {
      if (!said.getServiceDataUUID(i).equals(BLEUUID((uint16_t)0xFCD2))) continue;
      Heard h;
      const String data = said.getServiceData(i);
      strlcpy(h.address, said.getAddress().toString().c_str(), sizeof(h.address));
      if (readBthome((const uint8_t *)data.c_str(), data.length(), h.reading)) xQueueSend(heard, &h, 0);
    }
  }
};

void setup() {
  Serial.begin(115200);
  heard = xQueueCreate(16, sizeof(Heard));

  // The first try sometimes fails: start over when it takes more than 10 seconds.
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(100);
  }
  device.onHello([](const String &name) { Serial.println("I am " + name); });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });
  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");

  BLEDevice::init("");
  BLEScan *scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(new Ear(), true);  // true: each time, not only the first
  scan->setActiveScan(false);                           // listen, ask nothing
  scan->setInterval(100);                               // Wi-Fi uses the same antenna: listen half
  scan->setWindow(50);                                  // of the time, and leave it the rest
  scan->start(0, nullptr);                              // 0: without end
}

void loop() {
  device.loop();

  static struct {
    int number = -1;  // of the last message sent
    uint32_t at = 0;
  } last[sizeof(SENSORS) / sizeof(SENSORS[0])];
  Heard h;
  while (xQueueReceive(heard, &h, 0)) {
    int which = -1, i = 0;
    for (const char *address : SENSORS) {
      if (strcasecmp(address, h.address) == 0) which = i;
      i++;
    }
    if (which < 0) {
      Serial.printf("%s is near (%.1f C). Not in SENSORS, so not sent\n", h.address, h.reading.temperature);
      continue;
    }
    SandboxKitChild &sensor = gateway.child(h.address, "bthome");
    // The same message is said many times: send it once. One without a number: once a minute.
    auto &before = last[which];
    if (before.at && (h.reading.number >= 0 ? h.reading.number == before.number : millis() - before.at < 60000)) {
      sensor.heard();
      continue;
    }
    before.number = h.reading.number;
    before.at = millis() | 1;
    JsonDocument values;
    if (!isnan(h.reading.temperature)) values["temperature"] = h.reading.temperature;
    if (!isnan(h.reading.humidity)) values["humidity"] = h.reading.humidity;
    if (h.reading.battery >= 0) values["battery"] = h.reading.battery;
    sensor.send("room", values.as<JsonObjectConst>());
    Serial.printf("%s: %.2f C, %.2f %%\n", h.address, h.reading.temperature, h.reading.humidity);
  }
}
