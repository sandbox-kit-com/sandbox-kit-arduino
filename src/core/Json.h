#pragma once

#include <Arduino.h>
#include <type_traits>

/// Limits of memory. Set them for the whole build (build_opt.h, build_flags), not in the sketch.
#ifndef SANDBOX_KIT_MAX_ANSWER
#if defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO_ARCH_RP2040)
#define SANDBOX_KIT_MAX_ANSWER 16384  ///< Longer answers fail instead of using up the memory.
#else
#define SANDBOX_KIT_MAX_ANSWER 4096
#endif
#endif
#ifndef SANDBOX_KIT_BATCH_BYTES
#if defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO_ARCH_RP2040)
#define SANDBOX_KIT_BATCH_BYTES 6000  ///< Records in one request, so that the body fits in memory.
#else
#define SANDBOX_KIT_BATCH_BYTES 1500
#endif
#endif

/// A piece of JSON text, inside a text that lives longer. The library reads answers with this: it
/// finds the few values it needs, and ArduinoJson comes in only with the callbacks that hand you a
/// JsonObject.
struct SandboxKitJson {
  const char *at = nullptr;
  size_t length = 0;

  explicit operator bool() const { return at != nullptr; }
  bool isObject() const { return at && *at == '{'; }
  /// The value of a key of this object (not of the objects inside it).
  SandboxKitJson operator[](const char *key) const;
  /// The next value of this array; start with an empty `item`. False at the end.
  bool next(SandboxKitJson &item) const;
  /// A text without its quotes and escapes; a number or true as it is written; "" for null.
  String text() const;
  int64_t number(int64_t otherwise = 0) const;
  bool is(const char *raw) const { return at && strlen(raw) == length && memcmp(at, raw, length) == 0; }
};

/// Values as JSON text.
String sandboxKitJson(const char *text);
String sandboxKitJson(int64_t number);
String sandboxKitJson(double number);
inline String sandboxKitJson(const String &text) { return sandboxKitJson(text.c_str()); }
inline String sandboxKitJson(bool value) { return value ? "true" : "false"; }
inline String sandboxKitJson(decltype(nullptr)) { return "null"; }
inline String sandboxKitJson(float number) { return sandboxKitJson((double)number); }
template <typename T, typename = typename std::enable_if<std::is_integral<T>::value>::type>
String sandboxKitJson(T number) { return sandboxKitJson((int64_t)number); }
