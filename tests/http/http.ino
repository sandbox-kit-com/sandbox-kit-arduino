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
  ask("/busy", "{}");
  ask("/too-long", "{}");
  ask("/plain", "{}");
  Serial.println("END");
}

void loop() { delay(10); }
