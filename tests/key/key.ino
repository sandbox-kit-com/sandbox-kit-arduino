// SandboxKitKey on a PC, with a signer that only writes down what it is given. The server is in test_key.py.
#include <SandboxKitKey.h>
#include <WiFi.h>

struct Pen : SandboxKitSigner {
  int count = 0;
  const char *begin() override { return nullptr; }
  String publicKey() override { return "PEM\nof the key\n"; }
  String fingerprint() override { return "f1"; }
  String sha256(const String &text) override { return "<" + String((unsigned)text.length()) + ">"; }
  String sign(const String &message) override {
    String s = String(++count) + "|" + message;
    s.replace("\n", "|");
    return s;
  }
};

static WiFiClient client;
static SandboxKitDevice device(client);
static Pen pen;
static SandboxKitKey key(device, pen);

void setup() {
  Serial.begin(115200);
  while (!Serial.available()) {
    Serial.println("PORT?");
    delay(200);
  }
  const String port = Serial.readStringUntil('\n');
  device.setHardwareId("aa:01");
  device.setProvisioningToken("pt_1");
  device.onHello([](const String &) { Serial.printf("HELLO %s\n", device.authentication().c_str()); });
  device.onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
  Serial.printf("KEY %d\n", key.begin());
  device.begin("http://127.0.0.1:" + port + "/v1/w/w1");
}

void loop() {
  device.loop();
  delay(1);
}
