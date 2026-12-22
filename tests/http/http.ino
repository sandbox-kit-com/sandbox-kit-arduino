// The HTTP part alone, against a small server in the test (test_http.py) that answers in every way
// a real one may. The test says the port, then the cases run.
#include <SandboxKitIoT.h>
#include <WiFi.h>

static WiFiClient client;
static SandboxKitHttp http(client);

static void ask(const char *path, const String &body) {
  uint32_t longest = 0;
  bool sent = http.post(path, body, "tt_1", "k-1");
  SandboxKitTransport::State state = sent ? SandboxKitTransport::BUSY : SandboxKitTransport::FAILED;
  const uint32_t start = millis();
  while (state == SandboxKitTransport::BUSY && millis() - start < 5000) {
    const uint32_t t = micros();
    state = http.poll();
    const uint32_t took = micros() - t;
    if (took > longest) longest = took;
    delay(1);
  }
  Serial.printf("CASE %s %s status=%d length=%u end=%s retry=%ld blocked=%s\n", path,
    state == SandboxKitTransport::DONE ? "done" : state == SandboxKitTransport::FAILED ? "failed" : "busy", http.status,
    (unsigned)http.answer.length(), http.answer.length() > 3 ? http.answer.substring(http.answer.length() - 3).c_str() : "-", http.retryAfter,
    longest < 100000 ? "no" : "yes");
}

/// What the library writes and reads as JSON without ArduinoJson.
static void json() {
  Serial.println("JSON " + sandboxKitJson(25.3f) + " " + sandboxKitJson(-0.25) + " " + sandboxKitJson(-7.0) + " " + sandboxKitJson(0.00001) + " " +
    sandboxKitJson(1e20) + " " + sandboxKitJson(1797584400000LL) + " " + sandboxKitJson((uint8_t)200) + " " + sandboxKitJson(INT64_MIN) + " " +
    sandboxKitJson(true) + " " + sandboxKitJson(nullptr) + " " + sandboxKitJson("a\"b\\\n"));
  const char *text = " {\"a\": {\"b\": \"x}\\\"y\"}, \"b\":-12 ,\"c\":[ {\"i\":\"7\"},[1,2], \"z\" ],\"d\":null,\"e\":\"\"}";
  SandboxKitJson j, item;
  j.at = text + 1;
  j.length = strlen(j.at);
  int items = 0;
  while (j["c"].next(item)) items++;
  SandboxKitJson first;
  j["c"].next(first);
  Serial.printf("READ %s %d %d %d %d %d %d\n", j["a"]["b"].text().c_str(), (int)j["b"].number(), items, (int)first["i"].number(),
    (int)(bool)j["d"], (int)(bool)j["e"], (int)(bool)j["f"]);
  // Cut off in the middle, and not JSON at all: nothing is found, and nothing beyond the end is read.
  int found = 0;
  for (size_t n = 0; n < strlen(text + 1); n++) {
    SandboxKitJson part;
    part.at = text + 1;
    part.length = n;
    if (part["e"]) found++;
    SandboxKitJson i;
    for (int k = 0; k < 10 && part["c"].next(i); k++) {}
  }
  SandboxKitJson page;
  page.at = "<html>\"ok\":1";
  page.length = 13;
  Serial.printf("CUT %d %d\n", found, (int)(bool)page["ok"]);
}

/// SandboxKitSender: one record after another.
static void sender(long port) {
  static WiFiClient own;
  static SandboxKitSender sender(own);
  sender.begin("http://127.0.0.1:" + String(port) + "/base");
  sender.setKey("ak_1");
  const bool first = sender.send("plain", "temperature", 25.3), second = sender.send("plain", "too", "soon");
  while (sender.loop()) delay(1);
  Serial.printf("SENDER %d %d %d", first, second, sender.status());
  sender.send("busy", "place", String("here"));
  while (sender.loop()) delay(1);
  Serial.printf(" %d\n", sender.status());
}

void setup() {
  Serial.begin(115200);
  Serial.println("PORT?");
  while (!Serial.available()) delay(5);
  const long port = Serial.parseInt();
  http.setUrl("http://127.0.0.1:" + String(port) + "/base/");
  http.maxAnswer = 4000;
  String big;
  for (int i = 0; i < 3000; i++) big += 'x';
  ask("/plain", "{}");
  ask("/chunked", big);
  ask("/continue", "{}");
  ask("/until-close", "{}");
  ask("/plain", "{}");
  ask("/drop", "{}");
  ask("/truncated", "{}");
  ask("/slow", "{}");
  ask("/short", "{}");  // the server keeps this connection for 2 seconds
  delay(1500);
  ask("/plain", "{}");
  ask("/busy", "{}");
  ask("/too-long", "{}");
  ask("/plain", "{}");
  json();
  sender(port);
  Serial.println("END");
}

void loop() { delay(10); }
