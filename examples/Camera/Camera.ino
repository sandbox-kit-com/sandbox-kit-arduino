// A camera that takes a photo when it is asked to. Why it is done this way: "Sending photos" at
// https://iot.sandbox-kit.com/docs/files.html
//
// 1. Make a workspace at https://iot.sandbox-kit.com/ and fill in WORKSPACE and the Wi-Fi.
// 2. Choose your board (AI Thinker ESP32-CAM here). For another one, change the pins below: they are
//    in the example ESP32 > Camera > CameraWebServer of the board package.
// 3. Upload, and send the device the command "photo". The photo is on the Files screen.
//
// Do not point it at people: anyone who knows the ID of the workspace may be able to read the photo.

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <SandboxKitFiles.h>
#include <esp_camera.h>

const char *WORKSPACE = "https://iot.sandbox-kit.com/v1/w/<ID>";
const char *WIFI_SSID = "";
const char *WIFI_PASSWORD = "";

WiFiClientSecure client;
SandboxKitDevice device(client);
SandboxKitFiles files(device);

bool startCamera() {
  camera_config_t c = {};
  // AI Thinker ESP32-CAM
  c.pin_pwdn = 32;
  c.pin_reset = -1;
  c.pin_xclk = 0;
  c.pin_sccb_sda = 26;
  c.pin_sccb_scl = 27;
  c.pin_d7 = 35;
  c.pin_d6 = 34;
  c.pin_d5 = 39;
  c.pin_d4 = 36;
  c.pin_d3 = 21;
  c.pin_d2 = 19;
  c.pin_d1 = 18;
  c.pin_d0 = 5;
  c.pin_vsync = 25;
  c.pin_href = 23;
  c.pin_pclk = 22;

  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_SVGA;  // 800 x 600: far below the 256 KB a file may have
  c.jpeg_quality = 12;            // smaller is better, and larger in bytes
  c.fb_count = 1;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  return esp_camera_init(&c) == ESP_OK;
}

bool takePhoto(JsonObject result) {
  // The one in the buffer is from the time before: give it back, and take a new one.
  camera_fb_t *photo = esp_camera_fb_get();
  if (photo) esp_camera_fb_return(photo);
  photo = esp_camera_fb_get();
  if (!photo) {
    result["error"] = "the camera gives no photo";
    return false;
  }
  // It returns when the photo is there: only then is the command done.
  const bool sent = files.put("cam1/latest.jpg", photo->buf, photo->len);
  result["size"] = photo->len;
  esp_camera_fb_return(photo);
  if (sent) result["file"] = "cam1/latest.jpg";
  else result["error"] = files.error().message;
  return sent;
}

void setup() {
  Serial.begin(115200);
  if (!startCamera()) Serial.println("The camera does not start: check the pins, and that PSRAM is on");

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) delay(100);

  client.setInsecure();  // encrypted, but it does not check who answers. With setCACert() it does
  device.onHello([](const String &name) { Serial.println("I am " + name); });
  device.onError([](const SandboxKitError &e) { Serial.println(e.code + ": " + e.message); });
  device.onCommand("photo", [](JsonObjectConst, JsonObject result) { return takePhoto(result); });
  if (!device.begin(WORKSPACE)) Serial.println("Check WORKSPACE: it ends with /v1/w/ and the ID");
}

void loop() { device.loop(); }
