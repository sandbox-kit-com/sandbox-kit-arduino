// The board's own network and system calls, for the test sketch: Wi-Fi on ESP32, Ethernet on CH32V.
#pragma once

#if defined(ARDUINO_ARCH_CH32RV)
#include <CH32RV.h>
#include <Network.h>
#include <SandboxKitIoT.h>
#include <ch32rv_flash.h>

static NetworkClient plain;

static void joinNetwork() {
  if (!ETH.begin()) Serial.println("NET eth_begin failed");
  for (uint32_t t = millis(); !ETH.hasIP();) {
    delay(50);
    if (millis() - t > 10000) {
      t = millis();
      Serial.printf("NET no address, link=%d\n", (int)ETH.linkUp());
    }
  }
}
static void restartBoard() { CH32RV.restart(); }
static uint32_t freeHeap() { return CH32RV.getFreeHeap(); }
static String boardId() { return ETH.macAddress(); }

// As in the example LampEthernet.
/// Keeps the device token in the flash of the chip, so that the board stays authenticated after a
/// restart. Written only when a token comes or goes: this flash wears out (10,000 times on some
/// chips). It is not encrypted.
struct KeptToken {
  uint16_t version;
  char workspace[20], token[64];
};
CH32RV_FLASH_STORE_DUAL(KeptToken, keptToken);  // two copies: power lost while writing leaves the older

class FlashTokenStore : public SandboxKitTokenStore {
public:
  String load(const String &workspace) override {
    KeptToken k;
    return CH32RV_FLASH_READ(keptToken, &k) && k.version == 1 && workspace == k.workspace ? String(k.token) : String();
  }
  bool save(const String &workspace, const String &token) override {
    KeptToken k = {};
    if (workspace.length() >= sizeof(k.workspace) || token.length() >= sizeof(k.token)) return false;
    if (load(workspace) == token) return true;
    k.version = 1;
    strcpy(k.workspace, workspace.c_str());
    strcpy(k.token, token.c_str());
    return CH32RV_FLASH_WRITE(keptToken, &k);
  }
};
static FlashTokenStore tokenStore;
#define BOARD_STORE 1

#else
#include <WiFi.h>
#include <WiFiClientSecure.h>

static WiFiClient plain;
static WiFiClientSecure tls;
#define BOARD_TLS 1

static void joinNetwork() {
  for (;;) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 200 && WiFi.status() != WL_CONNECTED; i++) delay(50);
    if (WiFi.status() == WL_CONNECTED) return;
    Serial.printf("NET not connected (%d), again\n", (int)WiFi.status());
    WiFi.disconnect(true);
    delay(500);
  }
}
static void restartBoard() { ESP.restart(); }
static uint32_t freeHeap() { return ESP.getFreeHeap(); }
static String boardId() { return String(); }  // the library knows it
#endif
