// A camera that sends a picture when it is asked to. There is no lens: the program draws the picture.
// Photos taken with a real camera may carry information about people and places, so do not send them to
// Sandbox Kit. Everything after takePicture() is the same as with a real one. More: "Sending large data"
// at https://iot.sandbox-kit.com/docs/files.html
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and fill in WORKSPACE and the Wi-Fi.
// 2. Upload, and send the device the command "photo".
// 3. The picture is on the Files screen. Ask again: the sun has moved, and the version is 2.

#include <WiFi.h>
#include <SandboxKitFiles.h>

const char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";
const char *WIFI_SSID = "";
const char *WIFI_PASSWORD = "";

WiFiClient client;
SandboxKitDevice device(client);
SandboxKitFiles files(device);

// A BMP of 160 x 120 with 5 colours: a header, the colours, then one byte for each dot, from the bottom.
const int W = 160, H = 120, HEAD = 14 + 40 + 5 * 4;
uint8_t picture[HEAD + W * H];

enum Colour : uint8_t { SKY, SUN, TABLE, POT, LEAF };
const uint8_t COLOURS[] = {235, 200, 150, 0, 70, 205, 250, 0, 60, 90, 120, 0, 60, 95, 190, 0, 75, 150, 70, 0};  // blue, green, red, 0

Colour dot(int x, int y, int sun) {
  if (sq(x - sun) + sq(y - 20) < 100) return SUN;
  if (y >= 70 && y < 100 && abs(x - 80) < 26 - (y - 70) / 4) return POT;
  if (sq((x - 80) / 20.0f) + sq((y - 52) / 22.0f) < 1) return LEAF;
  return y >= 95 ? TABLE : SKY;
}

void takePicture() {
  static int count = 0;
  const uint32_t head[] = {sizeof picture, 0, HEAD, 40, W, H, 1 | 8 << 16, 0, W * H, 2835, 2835, 5, 0};
  picture[0] = 'B';
  picture[1] = 'M';
  memcpy(picture + 2, head, sizeof head);
  memcpy(picture + 54, COLOURS, sizeof COLOURS);
  const int sun = 20 + count++ * 15 % 120;
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) picture[HEAD + (H - 1 - y) * W + x] = dot(x, y, sun);
  }
}

bool photo(JsonObject result) {
  takePicture();
  // It returns when the picture is there: only then is the command done.
  if (!files.put("cam1/latest.bmp", picture, sizeof picture, "image/bmp")) {
    result["error"] = files.error().message;
    return false;
  }
  result["file"] = "cam1/latest.bmp";
  return true;
}

void setup() {
  Serial.begin(115200);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) delay(100);

  device.onHello([](const String &name) { Serial.println("I am " + name); });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });
  device.onCommand("photo", [](JsonObjectConst, JsonObject result) { return photo(result); });
  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() { device.loop(); }
