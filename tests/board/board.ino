// A real board against a real server. The test says what to do, one line at a time:
//   ca <PEM with \n written as |>    check the server with this certificate (https://)
//   begin <url>                      start the device
//   send <n>                         a record {"n": <n>} to the channel "room"
//   stats                            the longest loop() while connected and idle, and free memory
//   restart
//   fresh                            restart, unless no device was started yet
// Until a device is started, it says READY every second.
#include <SandboxKitIoT.h>
#include "net.h"

static SandboxKitDevice *device;
static String ca, line;
static uint32_t longestWaiting, longestAny, leastHeap = UINT32_MAX;

static void start(const String &url) {
#if defined(BOARD_TLS)
  if (url.startsWith("https://")) {
    tls.setCACert(ca.c_str());
    device = new SandboxKitDevice(tls);
  }
#endif
  if (!device) device = new SandboxKitDevice(plain);
  if (boardId().length()) device->setHardwareId(boardId());
#if defined(BOARD_STORE)
  device->setTokenStore(tokenStore);
#endif
  device->onHello([](const String &name) { Serial.printf("HELLO %s %s\n", name.c_str(), device->authentication().c_str()); });
  device->onDeviceToken([](const String &) { Serial.println("TOKEN saved"); });
  device->onDesired([](JsonObjectConst value) {
    if (value["led"].isNull()) return;
    Serial.printf("LED %s\n", value["led"].as<const char *>());
    device->report("led", value["led"].as<const char *>());
  });
  device->onCommand("beep", [](JsonObjectConst args, JsonObject result) {
    Serial.printf("BEEP %d\n", args["ms"].as<int>());
    result["beeped"] = args["ms"];
    return true;
  });
  device->onError([](const SandboxKitError &e) { Serial.printf("ERROR %d %s\n", e.status, e.code.c_str()); });
  Serial.printf("BEGIN %d\n", (int)device->begin(url));
}

static void obey(const String &text) {
  const int space = text.indexOf(' ');
  const String word = space < 0 ? text : text.substring(0, space), rest = space < 0 ? String() : text.substring(space + 1);
  if (word == "ca") {
    ca = rest;
    ca.replace("|", "\n");
    Serial.printf("CA %u\n", (unsigned)ca.length());
  } else if (word == "begin") {
    start(rest);
  } else if (word == "send") {
    device->send("room", "n", rest.toInt());
  } else if (word == "stats") {
    Serial.printf("STATS waiting=%lu any=%lu heap=%lu\n", (unsigned long)longestWaiting, (unsigned long)longestAny, (unsigned long)leastHeap);
    longestWaiting = longestAny = 0;
  } else if (word == "restart" || (word == "fresh" && device)) {
    restartBoard();
  }
}

void setup() {
#if defined(BOARD_TLS)
  Serial.setRxBufferSize(4096);  // for the certificate
#endif
  Serial.begin(115200);
  Serial.println("BOOT");
  joinNetwork();
}

void loop() {
  static uint32_t said = 0;
  if (!device && millis() - said > 1000) {
    said = millis();
    Serial.println("READY");
  }
  if (device) {
    const bool waiting = device->phase() == SandboxKitDevice::WAITING;
    const uint32_t t = millis();
    device->loop();
    const uint32_t took = millis() - t, heap = freeHeap();
    if (heap < leastHeap) leastHeap = heap;
    if (took > longestAny) longestAny = took;
    // Still waiting after it: this one had nothing to connect or to send.
    if (waiting && device->phase() == SandboxKitDevice::WAITING && took > longestWaiting) longestWaiting = took;
  }
  while (Serial.available()) {
    const char c = Serial.read();
    if (c == '\n') {
      obey(line);
      line = "";
    } else if (c != '\r') {
      line += c;
    }
  }
}
