// SandboxKitCertificate on a PC, with a signer that always gives the same signature. The server is in test_certificate.py.
#include <SandboxKitCertificate.h>
#include <WiFi.h>

struct Pen : SandboxKitSigner {
  String place;
  size_t signedBytes = 0;
  const char *begin() override { return nullptr; }
  String publicKey() override { return "-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEBvkHoj7MPSK+Fv7XB3XYbKuCZrkw\nP512t3b7uYjkZuwiNncF5VEmTAlb37CUazxYsfPwu6BIVHQDngG0ssgZ1g==\n-----END PUBLIC KEY-----\n"; }
  String fingerprint() override { return "f1"; }
  String sha256(const String &text) override { return "<" + String((unsigned)text.length()) + ">"; }
  String sign(const String &message) override {
    signedBytes = message.length();
    return "MEUCIQDmigXoiRXi4SAL6ZfNdw+UNUAt4GGFOsCGdD+TFv6s1gIgUhKhjY+Ivrhq5UuwYN+YXzTz+3LymwCOazB5Dw3hSSI=";
  }
  bool keep(const String &text) override {
    Serial.printf("KEEP %s\n", text.c_str());
    place = text;
    return true;
  }
  String kept() override { return place; }
};

static WiFiClient client;
static SandboxKitDevice device(client);
static Pen pen;
static SandboxKitKey key(device, pen);
static SandboxKitCertificate certificate(key);

void setup() {
  Serial.begin(115200);
  while (!Serial.available()) {
    Serial.println("PORT?");
    delay(200);
  }
  const String port = Serial.readStringUntil('\n');
  pen.place = Serial.readStringUntil('\n');
  device.setHardwareId("aa:01");
  device.onHello([](const String &) { Serial.printf("HELLO %s\n", device.authentication().c_str()); });
  device.onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
  const bool early = certificate.begin();  // before the key: refused
  const bool ready = key.begin(), good = certificate.begin();
  Serial.printf("BEGIN %d %d %d\n", early, ready, good);
  device.begin("http://127.0.0.1:" + port + "/v1/w/w1");
}

void loop() {
  device.loop();
  delay(1);
}
