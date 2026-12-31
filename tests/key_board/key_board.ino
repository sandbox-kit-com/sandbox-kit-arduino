// A key on a real board (test_key_board.py), one line at a time: ca <PEM with \n written as |>, begin <url>, certificate <url> (begin, with one), forget, restart.
#include <Preferences.h>
#include <SandboxKitCertificate.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

static WiFiClient plain;
static WiFiClientSecure tls;
static SandboxKitDevice *device;
static SandboxKitKey *key;
static SandboxKitCertificate *certificate;
static String ca;

static void obey(const String &line) {
  const int space = line.indexOf(' ');
  const String word = space < 0 ? line : line.substring(0, space), rest = space < 0 ? String() : line.substring(space + 1);
  if (word == "ca") {
    ca = rest;
    ca.replace("|", "\n");
    Serial.printf("CA %u\n", (unsigned)ca.length());
  } else if (word == "begin" || word == "certificate") {
    if (rest.startsWith("https")) tls.setCACert(ca.c_str());
    device = rest.startsWith("https") ? new SandboxKitDevice(tls) : new SandboxKitDevice(plain);
    key = new SandboxKitKey(*device);
    uint32_t t = millis();
    const bool ready = key->begin();
    Serial.printf("KEY %d %s in %u ms %s\n", ready, key->fingerprint().c_str(), (unsigned)(millis() - t), ready ? "" : key->error());
    if (word == "certificate") {
      certificate = new SandboxKitCertificate(*key);
      Serial.printf("KEPT %d [%s]\n", certificate->begin(), certificate->fingerprint().c_str());
    }
    t = micros();
    sandboxKitPlatformSigner()->sign("a message");
    Serial.printf("SIGN %u us heap=%u\n", (unsigned)(micros() - t), (unsigned)ESP.getFreeHeap());
    device->onHello([](const String &name) { Serial.printf("HELLO %s %s\n", name.c_str(), device->authentication().c_str()); });
    device->onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s %s\n", e.status, e.code.c_str(), e.message.c_str()); });
    Serial.printf("BEGIN %d\n", (int)device->begin(rest));
  } else if (word == "forget") {
    Preferences p;
    p.begin("sandboxkit", false);
    p.clear();
    p.end();
    ESP.restart();
  } else if (word == "restart") {
    ESP.restart();
  }
}

void setup() {
  Serial.setRxBufferSize(4096);  // for the certificate
  Serial.begin(115200);
  Serial.println("STARTED");
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 200 && WiFi.status() != WL_CONNECTED; i++) delay(50);
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect(true);
  }
}

void loop() {
  static uint32_t said = 0;
  static String line;
  if (!device && millis() - said > 1000) {
    said = millis();
    Serial.println("READY");
  }
  if (device) device->loop();
  static String shown;
  if (certificate && certificate->fingerprint() != shown) {
    shown = certificate->fingerprint();
    Serial.printf("CERTIFICATE [%s] heap=%u stack=%u\n", shown.c_str(), (unsigned)ESP.getMinFreeHeap(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  }
  while (Serial.available()) {
    const char c = Serial.read();
    if (c == '\n') {
      const String l = line;
      line = "";
      obey(l);
    } else if (c != '\r') {
      line += c;
    }
  }
}
