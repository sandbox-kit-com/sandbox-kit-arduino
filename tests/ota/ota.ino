// SandboxKitOta on a PC: the flash and the bootloader are played here, the server in test_ota.py.
#include <SandboxKitOta.h>
#include <WiFi.h>

static uint32_t ahead = 0;
static uint32_t clockMs() { return millis() + ahead; }

/// Two slots of a pretended board. What is in the slot is the version the new firmware says it has.
struct Board : SandboxKitUpdater {
  String slot, kept_note, reason, running = "1.0.0", before;
  size_t written = 0;
  bool next = false, trial = false, wentBack = false, restarted = false;

  bool genuine(const String &signature, const String &sha256, const String &key) override { return signature == "by-" + key && sha256.length() == 64; }
  const char *begin(size_t size) override {
    slot = String();
    written = 0;
    return size > 100000 ? "it does not fit" : nullptr;
  }
  const char *write(const uint8_t *data, size_t length) override {
    for (size_t i = 0; i < length && written + i < 5; i++) slot += (char)data[i];
    written += length;
    return nullptr;
  }
  const char *end(const String &sha256) override { return sha256.startsWith("bad") ? "the SHA-256 does not match" : nullptr; }
  const char *activate() override { next = true; return nullptr; }
  void abort() override {}
  Boot boot() override { return trial ? TRIAL : wentBack ? WENT_BACK : NORMAL; }
  bool keep() override { trial = false; return true; }
  void goBack(const String &w) override { reason = w; start(); }
  String why() override { return reason; }
  void restart() override { start(); }
  String note() override { return kept_note; }
  bool setNote(const String &n) override { kept_note = n; reason = String(); return true; }

  /// What the bootloader does.
  void start() {
    restarted = true;
    if (next) {
      next = false;
      before = running;
      running = slot;
      trial = true;
      wentBack = false;
    } else if (trial) {
      trial = false;
      wentBack = true;
      running = before;
    }
  }
};

static Board board;
static WiFiClient client;
static String url;
static int asked = 0;
static size_t progress = 0;

/// One run of the firmware, from a start to a restart (or for some time).
static void run(const char *what, uint32_t ms, const char *says = nullptr, bool reaches = true) {
  Serial.printf("RUN %s %s trial=%d\n", what, board.running.c_str(), board.trial);
  while (Serial.read() != 'g') delay(1);  // the server of the test is set for this run
  board.restarted = false;
  SandboxKitDevice device(client);
  SandboxKitOta ota(device, "KEY", board);
  device.setClock(clockMs);
  device.setHardwareId("host-1");
  device.setHardware("esp32");
  device.setBatchMs(0);
  device.setFirmwareVersion(says ? String(says) : board.running);
  ota.onStart([](const String &version) { return ++asked != 1; });  // not the first time
  ota.onProgress([](size_t done, size_t total) { progress = done * 100 / total; });
  ota.onRestart([]() { Serial.println("RESTARTING"); });
  device.onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
  if (!ota.begin()) {
    Serial.printf("NOT BEGUN restarted=%d\n", board.restarted);
    return;
  }
  device.begin(url);
  const uint32_t start = millis();
  while (reaches && !board.restarted && millis() - start < ms) {
    device.loop();
    delay(1);
  }
  Serial.printf("STOP restarted=%d busy=%d progress=%u note=%s\n", board.restarted, ota.busy(), (unsigned)progress, board.kept_note.c_str());
}

void setup() {
  Serial.begin(115200);
  Serial.println("PORT?");
  while (!Serial.available()) delay(5);
  url = "http://127.0.0.1:" + String(Serial.parseInt()) + "/v1/w/w1";
  while (Serial.available()) Serial.read();
  run("good", 5000);
  run("good-new", 1500);
  run("good-again", 800);
  run("signature", 1500);
  run("sha", 1500);
  run("big", 1500);
  run("cut", 1500);
  board.setNote("");
  run("cut-later", 1500);  // the time to wait after a cut is not over
  // "crash": installed, then it restarts before it reaches the server.
  run("crash", 5000);
  run("crash-new", 0, nullptr, false);
  board.start();
  run("crash-back", 1500);
  run("crash-again", 1000);
  // "forgot": the new firmware says it is something else.
  run("forgot", 5000);
  run("forgot-new", 1000, "1.1.0");
  run("forgot-back", 1500);
  Serial.println("END");
}

void loop() { delay(10); }
