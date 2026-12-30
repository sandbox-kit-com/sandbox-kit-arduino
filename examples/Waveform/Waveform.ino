// Measures finely for 5 seconds when it is asked to, and sends everything as one file: far too much for
// a record. Why it is done this way: "Sending large data" at https://iot.sandbox-kit.com/docs/files.html
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and fill in WORKSPACE and the Wi-Fi.
// 2. Upload, and send the device the command "measure".
// 3. The CSV is on the Files screen. Download it and draw it in a spreadsheet.
//
// The values are computed, so you need no sensor. Send only what anybody may see: whoever knows the ID
// of the workspace may be able to read it.

#include <WiFi.h>
#include <SandboxKitFiles.h>

const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";
const char *WIFI_SSID = "";
const char *WIFI_PASSWORD = "";
const int COUNT = 5000;  // one value a millisecond

WiFiClient client;
SandboxKitDevice device(client);
SandboxKitFiles files(device);

// With an acceleration sensor, read it here, one value every millisecond.
float vibration(int ms) {
  const float t = ms / 1000.0f;
  return sinf(2 * PI * 50 * t) + 0.3f * sinf(2 * PI * 120 * t) + random(-100, 101) / 1000.0f;
}

bool measure(JsonObject result) {
  String csv = "ms,g\n";
  if (!csv.reserve(COUNT * 12)) {  // taken at once, it does not grow line by line
    result["error"] = "not enough memory";
    return false;
  }
  for (int ms = 0; ms < COUNT; ms++) {
    csv += ms;
    csv += ',';
    csv += String(vibration(ms), 3);
    csv += '\n';
  }
  // It returns when the file is there: only then is the command done.
  if (!files.put("pump1/latest.csv", csv)) {
    result["error"] = files.error().message;
    return false;
  }
  result["file"] = "pump1/latest.csv";
  result["size"] = csv.length();
  return true;
}

void setup() {
  Serial.begin(115200);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) delay(100);

  device.onHello([](const String &name) { Serial.println("I am " + name); });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });
  device.onCommand("measure", [](JsonObjectConst, JsonObject result) { return measure(result); });
  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() { device.loop(); }
