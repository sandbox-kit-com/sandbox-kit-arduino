// The board's own network and system calls, for the test sketch: Wi-Fi on ESP32, Ethernet on CH32V.
#pragma once

#if defined(ARDUINO_ARCH_CH32RV)
#include <CH32RV.h>
#include <Network.h>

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
#endif
