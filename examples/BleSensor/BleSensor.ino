// A thermometer that only speaks Bluetooth (BLE), for trying BleGateway without buying one. ESP32 family.
//
// It needs no Wi-Fi and no workspace: it says its values to everybody near, in the BTHome format
// (https://bthome.io), as many thermometers do. The values are made up. Upload it to a second board,
// and copy the address it prints into BleGateway.

#include <BLEDevice.h>

void setup() {
  Serial.begin(115200);
  BLEDevice::init("");
}

void loop() {
  static uint8_t number = 0;
  number++;  // tells new values from the same ones heard twice
  const int16_t temperature = 2200 + number % 50 * 10;  // 22.00 to 26.90, in 1/100 degrees
  const uint16_t humidity = 4500 + number % 20 * 50;    // 45.00 to 54.50, in 1/100 %

  const uint8_t says[] = {
    0x40,          // BTHome version 2, not encrypted
    0x00, number,  // the number of this message
    0x01, 97,      // battery, %
    0x02, (uint8_t)temperature, (uint8_t)(temperature >> 8),
    0x03, (uint8_t)humidity, (uint8_t)(humidity >> 8),
  };
  String data;
  for (const uint8_t b : says) data += (char)b;

  BLEAdvertisementData message;
  message.setFlags(0x06);
  message.setServiceData(BLEUUID((uint16_t)0xFCD2), data);
  BLEAdvertising *advertising = BLEDevice::getAdvertising();
  advertising->stop();
  advertising->setAdvertisementData(message);
  advertising->start();

  Serial.printf("%s says no. %u: %.2f C, %.2f %%\n", BLEDevice::getAddress().toString().c_str(), number, temperature / 100.0, humidity / 100.0);
  delay(10000);
}
