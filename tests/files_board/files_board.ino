// Files from a real board (test_files_board.py), one line at a time:
//   ca <PEM with \n written as |>
//   begin <url>
//   photo <n>       puts 30 KB of computed bytes, reads it back and compares
//   file            the same from LittleFS, in pieces
#include <LittleFS.h>
#include <SandboxKitFiles.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

static const size_t SIZE = 30000;
static WiFiClient plain;
static WiFiClientSecure tls;
static SandboxKitDevice *device;
static SandboxKitFiles *files;
static uint8_t *photo;
static String ca;

static void fail(const char *what) { Serial.printf("FAILED %s %d %s %s\n", what, files->error().status, files->error().code.c_str(), files->error().message.c_str()); }

/// Compares what is printed to it with the photo.
struct Same : Print {
  size_t at = 0;
  bool same = true;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *data, size_t length) override {
    if (at + length > SIZE || memcmp(photo + at, data, length)) same = false;
    at += length;
    return length;
  }
};

static void obey(const String &line) {
  const int space = line.indexOf(' ');
  const String word = space < 0 ? line : line.substring(0, space), rest = space < 0 ? String() : line.substring(space + 1);
  if (word == "ca") {
    ca = rest;
    ca.replace("|", "\n");
    Serial.printf("CA %u\n", (unsigned)ca.length());
  } else if (word == "begin") {
    if (rest.startsWith("https")) tls.setCACert(ca.c_str());
    device = rest.startsWith("https") ? new SandboxKitDevice(tls) : new SandboxKitDevice(plain);
    files = new SandboxKitFiles(*device);
    device->onHello([](const String &name) { Serial.printf("HELLO %s\n", name.c_str()); });
    device->onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
    Serial.printf("BEGIN %d\n", (int)device->begin(rest));
  } else if (word == "photo" || word == "file") {
    for (size_t i = 0; i < SIZE; i++) photo[i] = (uint8_t)(i * 7 + i / 251 + rest.toInt());
    bool good;
    uint32_t t = millis();
    if (word == "photo") {
      good = files->put("cam1/latest.jpg", photo, SIZE);
    } else {
      File f = LittleFS.open("/photo.jpg", "w");
      f.write(photo, SIZE);
      f.close();
      f = LittleFS.open("/photo.jpg", "r");
      t = millis();
      good = files->put("cam1/file.jpg", f);
      f.close();
    }
    if (!good) return fail("put");
    const uint32_t up = millis() - t;
    t = millis();
    Same same;
    if (!files->get(word == "photo" ? "cam1/latest.jpg" : "cam1/file.jpg", same)) return fail("get");
    Serial.printf("DONE %s same=%d up=%u down=%u heap=%u least=%u\n", line.c_str(), same.same && same.at == SIZE, (unsigned)up, (unsigned)(millis() - t), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
  } else if (word == "restart") {
    ESP.restart();
  }
}

void setup() {
  Serial.setRxBufferSize(4096);  // for the certificate
  Serial.begin(115200);
  Serial.println("STARTED");
  photo = (uint8_t *)malloc(SIZE);
  LittleFS.begin(true);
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
