// SandboxKitFiles on a PC. The test says what to do, one word at a time; the server is in test_files.py.
#include <SandboxKitFiles.h>
#include <WiFi.h>

static WiFiClient client;
static SandboxKitDevice device(client);
static SandboxKitFiles files(device);
static uint8_t photo[30000], back[30000];

/// Like a file of LittleFS or SD.
struct Opened {
  size_t at = 0;
  int rewound = 0;
  bool broken = false;
  size_t size() { return sizeof photo; }
  bool seek(uint32_t to) { at = to; rewound++; return true; }
  int read(uint8_t *buffer, size_t most) {
    if (broken && at > 5000) return 0;
    if (most > 700) most = 700;  // less than asked for
    memcpy(buffer, photo + at, most);
    at += most;
    return (int)most;
  }
};

struct Paper : Print {
  String text;
  size_t write(uint8_t c) override { text += (char)c; return 1; }
};

static void said(const char *word, bool good) { Serial.printf("SAID %s %d %d %s\n", word, good, good ? 0 : files.error().status, good ? "" : files.error().code.c_str()); }

static void obey(const String &w) {
  const char *word = w.c_str();
  if (w == "put") {
    said(word, files.put("cam1/latest.jpg", photo, sizeof photo));
  } else if (w == "meta") {
    JsonDocument meta;
    meta["place"] = "玄関 \"1\" 😀";
    said(word, files.put("note", "こんにちは", "text/x-note", meta.as<JsonObjectConst>()));
  } else if (w == "open") {
    Opened file;
    const bool good = files.put("open.png", file);
    Serial.printf("REWOUND %d\n", file.rewound);
    said(word, good);
  } else if (w == "broken") {
    Opened file;
    file.broken = true;
    said(word, files.put("broken.png", file));
  } else if (w == "get") {
    size_t length = 0;
    memset(back, 0, sizeof back);
    const bool good = files.get("cam1/latest.jpg", back, sizeof back, length);
    Serial.printf("SAME %d %u\n", memcmp(photo, back, sizeof back) == 0, (unsigned)length);
    said(word, good);
  } else if (w == "small") {
    size_t length = 7;
    const bool good = files.get("cam1/latest.jpg", back, 100, length);
    said(word, good || length != 0);
  } else if (w == "text") {
    String text = "before";
    const bool good = files.get("note", text);
    Serial.printf("TEXT %s\n", text.c_str());
    said(word, good);
  } else if (w == "print") {
    Paper paper;
    const bool good = files.get("note", paper, 1);
    Serial.printf("TEXT %s\n", paper.text.c_str());
    said(word, good);
  } else if (w == "info") {
    SandboxKitFile f;
    const bool good = files.info("note", f);
    Serial.printf("INFO %s v%ld %s %u %s\n", f.name.c_str(), f.version, f.type.c_str(), (unsigned)f.size, f.meta.c_str());
    said(word, good);
  } else if (w == "list") {
    const bool good = files.list("many/", [](const SandboxKitFile &f) { Serial.printf("FILE %s\n", f.name.c_str()); return true; });
    said(word, good);
  } else if (w == "first") {
    said(word, files.list("", [](const SandboxKitFile &f) { Serial.printf("FILE %s\n", f.name.c_str()); return false; }));
  } else if (w == "remove") {
    said(word, files.remove("note"));
  } else if (w == "missing") {
    String text;
    said(word, files.get("nothing", text));
  } else if (w == "name") {
    said(word, files.put("a b", "x"));
  } else if (w == "stopped") {
    device.stop();
    said(word, files.put("x", "x"));
  }
}

void setup() {
  Serial.begin(115200);
  for (size_t i = 0; i < sizeof photo; i++) photo[i] = (uint8_t)(i * 7 + i / 251);
  Serial.println("PORT?");
  while (!Serial.available()) delay(5);
  device.setHardwareId("host-1");
  device.setBatchMs(0);
  device.onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
  // From inside a command, which is where a device measures and sends.
  device.onCommand("photo", [](JsonObjectConst, JsonObject result) {
    result["file"] = "cam1/command.jpg";
    return files.put("cam1/command.jpg", photo, sizeof photo);
  });
  device.begin("http://127.0.0.1:" + String(Serial.parseInt()) + "/v1/w/w1");
}

void loop() {
  static String line;
  device.loop();
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (c != '\n') {
      if (c > ' ') line += c;
      continue;
    }
    const String w = line;
    line = "";
    if (w.length()) obey(w);
  }
  delay(1);
}
