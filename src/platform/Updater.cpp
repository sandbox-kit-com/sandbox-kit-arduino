#include "Updater.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <sodium.h>

namespace {

bool onTrial() {
  esp_ota_img_states_t state;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
}

esp_timer_handle_t trial = nullptr;

/// The two OTA slots of the ESP32. The bootloader goes back by itself when firmware on trial
/// restarts, for whatever reason.
class PlatformUpdater : public SandboxKitUpdater {
public:
  bool genuine(const String &signature, const String &sha256, const String &key) override {
    uint8_t s[crypto_sign_BYTES], h[crypto_hash_sha256_BYTES], k[crypto_sign_PUBLICKEYBYTES];
    size_t sn = 0, hn = 0, kn = 0;
    return sodium_base642bin(s, sizeof(s), signature.c_str(), signature.length(), nullptr, &sn, nullptr, sodium_base64_VARIANT_ORIGINAL) == 0 && sn == sizeof(s) &&
           sodium_hex2bin(h, sizeof(h), sha256.c_str(), sha256.length(), nullptr, &hn, nullptr) == 0 && hn == sizeof(h) &&
           sodium_base642bin(k, sizeof(k), key.c_str(), key.length(), nullptr, &kn, nullptr, sodium_base64_VARIANT_ORIGINAL) == 0 && kn == sizeof(k) &&
           crypto_sign_verify_detached(s, h, sizeof(h), k) == 0;
  }

  const char *begin(size_t size) override {
    abort();
    _slot = esp_ota_get_next_update_partition(nullptr);
    if (!_slot) return "this partition scheme has no second place for firmware";
    if (size > _slot->size) return "the firmware does not fit in the partition";
    // Erased as it is written, not all at the start: that would take seconds.
    if (esp_ota_begin(_slot, OTA_WITH_SEQUENTIAL_WRITES, &_handle) != ESP_OK) return "the flash could not be prepared";
    _open = true;
    crypto_hash_sha256_init(&_hash);
    return nullptr;
  }

  const char *write(const uint8_t *data, size_t length) override {
    if (!_open || esp_ota_write(_handle, data, length) != ESP_OK) return "writing to the flash failed (is it firmware for this board?)";
    crypto_hash_sha256_update(&_hash, data, length);
    return nullptr;
  }

  const char *end(const String &sha256) override {
    if (!_open) return "nothing was written";
    uint8_t hash[crypto_hash_sha256_BYTES];
    char hex[sizeof(hash) * 2 + 1];
    crypto_hash_sha256_final(&_hash, hash);
    if (!sha256.equalsIgnoreCase(sodium_bin2hex(hex, sizeof(hex), hash, sizeof(hash)))) {
      abort();
      return "the SHA-256 does not match";
    }
    _open = false;
    // Reads it back, and checks that it is firmware for this chip.
    return esp_ota_end(_handle) == ESP_OK ? nullptr : "it is not firmware for this chip";
  }

  const char *activate() override { return _slot && esp_ota_set_boot_partition(_slot) == ESP_OK ? nullptr : "the new firmware could not be made the next to start"; }

  void abort() override {
    if (_open) esp_ota_abort(_handle);
    _open = false;
  }

  Boot boot() override {
    if (onTrial()) return TRIAL;
    const esp_partition_t *bad = esp_ota_get_last_invalid_partition();
    return bad && bad != esp_ota_get_running_partition() ? WENT_BACK : NORMAL;
  }

  bool keep() override {
    if (trial) esp_timer_stop(trial);
    return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK;
  }

  void goBack(const String &why) override {
    set("ota_why", why);
    esp_ota_mark_app_invalid_rollback_and_reboot();
    ESP.restart();  // it could not: the bootloader goes back by itself
  }

  String why() override { return get("ota_why"); }
  void restart() override { ESP.restart(); }
  String note() override { return get("ota"); }
  bool setNote(const String &note) override { return set("ota_why", "") && set("ota", note); }

private:
  static String get(const char *key) {
    Preferences p;
    if (!p.begin("sandboxkit", true)) return String();
    const String s = p.isKey(key) ? p.getString(key, "") : String();
    p.end();
    return s;
  }
  static bool set(const char *key, const String &value) {
    Preferences p;
    if (!p.begin("sandboxkit", false)) return false;
    bool ok = true;
    if (value.length()) ok = p.putString(key, value) == value.length();
    else if (p.isKey(key)) ok = p.remove(key);
    p.end();
    return ok;
  }

  const esp_partition_t *_slot = nullptr;
  esp_ota_handle_t _handle = 0;
  crypto_hash_sha256_state _hash;
  bool _open = false;
};

PlatformUpdater updater;

}  // namespace

SandboxKitUpdater *sandboxKitPlatformUpdater() { return &updater; }

void sandboxKitPlatformTrial(uint32_t ms) {
  if (!onTrial()) return;
  esp_timer_create_args_t args = {};
  args.callback = [](void *) { updater.goBack("the new firmware did not reach the server in time"); };
  args.name = "sandboxkit_ota";
  if (esp_timer_create(&args, &trial) == ESP_OK) esp_timer_start_once(trial, (uint64_t)ms * 1000);
}

#elif defined(ARDUINO_ARCH_CH32RV) && !defined(SANDBOX_KIT_NO_FLASH_STORE)
#include <CH32RV.h>
#include <CH32RVHwTimer.h>
#include <Update.h>
#include <ch32rv_flash.h>

#include "Verify.h"

namespace {
/// Beside the device token at the end of the sketch's flash, which an update leaves alone. Written a
/// few times for each update.
struct Kept {
  uint32_t version;
  uint32_t started;  ///< 1: the restart into the new firmware was asked for.
  char note[100], why[120];
};
constexpr uint32_t VERSION = 0x534B4F01;
}  // namespace
// The name comes before sandboxKitToken: the token stays where a sketch without updates has it.
CH32RV_FLASH_STORE_DUAL(Kept, sandboxKitOta);

namespace {

Kept load() {
  Kept k;
  if (!CH32RV_FLASH_READ(sandboxKitOta, &k) || k.version != VERSION) {
    k = {};
    k.version = VERSION;
  }
  return k;
}

bool save(const Kept &k) {
  const Kept now = load();
  return memcmp(&now, &k, sizeof(k)) == 0 || CH32RV_FLASH_WRITE(sandboxKitOta, &k);
}

/// In every firmware that updates itself. An image of this core does not say how long it is, so one
/// that was cut short would be installed, and the board would stop. Looked for in what arrives; without
/// it, the new firmware could not be updated again either.
extern "C" uint8_t _ch32rv_image_end[];
struct Mark {
  uint32_t magic[2];
  const uint8_t *end;  ///< Its flash starts at 0, with the loader.
};
__attribute__((used, retain)) const volatile Mark mark = {{0x4B53A5C3, 0x3C5A41F0}, _ch32rv_image_end};

const char *problem() {
  switch (Update.getError()) {
    case UPDATE_ERROR_SPACE:
    case UPDATE_ERROR_NO_PARTITION: return "the firmware does not fit";
    case UPDATE_ERROR_MAGIC_BYTE: return "it is not firmware for this board, built with Remote Update turned on";
    case UPDATE_ERROR_SIZE:
    case UPDATE_ERROR_ABORT: return "it is not whole";
    default: return "writing to the flash failed";
  }
}

/// The loader of the core's "Remote Update" menu: it installs the new firmware after a restart and
/// keeps the one before, to go back to when the new one restarts without having been kept.
class PlatformUpdater : public SandboxKitUpdater {
public:
  bool genuine(const String &signature, const String &sha256, const String &key) override { return sandboxKitVerify(signature, sha256, key); }

  const char *begin(size_t size) override {
    _hash.begin();
    _size = size;
    _done = 0;
    _whole = false;
    return Update.begin(size) ? nullptr : problem();
  }
  const char *write(const uint8_t *data, size_t length) override {
    _hash.write(data, length);
    for (size_t i = 0; i < length; i++) look(data[i]);
    return Update.write(const_cast<uint8_t *>(data), length) == length ? nullptr : problem();
  }
  const char *end(const String &sha256) override {
    if (!sha256.equalsIgnoreCase(_hash.end())) {
      abort();
      return "the SHA-256 does not match";
    }
    if (!_whole) {
      abort();
      return "it is not whole, or not firmware for this board with SandboxKitOta in it";
    }
    return Update.end() ? nullptr : problem();
  }
  const char *activate() override { return Update.isPending() ? nullptr : "the new firmware could not be made the next to start"; }
  void abort() override { Update.abort(); }

  Boot boot() override {
    if (Update.isTrial()) return TRIAL;
    return load().started ? WENT_BACK : NORMAL;
  }
  bool keep() override {
    deadline = 0;  // first: a restart in the middle of what follows would leave no record
    Update.confirm();
    return !Update.isTrial();
  }
  void goBack(const String &why) override {
    Kept k = load();
    strncpy(k.why, why.c_str(), sizeof(k.why) - 1);
    k.why[sizeof(k.why) - 1] = 0;
    save(k);
    Update.restart();  // not kept: the loader puts the one before back
  }
  String why() override {
    const Kept k = load();
    return k.started && !k.why[0] ? "the new firmware stopped, or did not reach the server in time" : k.why;
  }

  void restart() override {
    if (Update.isPending()) {
      // What is written is only installed by this restart. Power lost before it changes nothing.
      Kept k = load();
      k.started = 1;
      save(k);
    }
    Update.restart();
  }

  String note() override { return load().note; }
  bool setNote(const String &note) override {
    Kept k = {};
    if (note.length() >= sizeof(k.note)) return false;
    k.version = VERSION;
    memcpy(k.note, note.c_str(), note.length());
    return save(k);
  }

  /// Every second while on trial. The chip does not restart when it crashes, so the watchdog does it,
  /// fed from here. It cannot be stopped: this goes on until the next restart, also after keep().
  /// Nothing is written from here: loop() may be in the middle of writing to the flash.
  static void tick() {
    CH32RV.wdtFeed();
    if (deadline && (int32_t)(millis() - deadline) >= 0) CH32RV.restart();
  }
  static volatile uint32_t deadline;

private:
  /// The mark is somewhere in the image, at a multiple of 4.
  void look(uint8_t byte) {
    _last[2] = _last[2] >> 8 | (uint32_t)byte << 24;
    if (++_done % 4) return;
    if (_last[0] == mark.magic[0] && _last[1] == mark.magic[1] && _last[2] == _size) _whole = true;
    _last[0] = _last[1];
    _last[1] = _last[2];
  }

  SandboxKitSha256 _hash;
  size_t _size = 0, _done = 0;
  uint32_t _last[3] = {};
  bool _whole = false;
};
volatile uint32_t PlatformUpdater::deadline = 0;

PlatformUpdater updater;

}  // namespace

// Without the loader, an update would replace the firmware with no way back.
SandboxKitUpdater *sandboxKitPlatformUpdater() {
#if defined(CH32RV_UPDATE_LOADER)
  return &updater;
#else
  return nullptr;
#endif
}

void sandboxKitPlatformTrial(uint32_t ms) {
  if (!Update.isTrial()) return;
  hw_timer_t *timer = timerBegin(10000);
  if (!timer) return;
  PlatformUpdater::deadline = (millis() + ms) | 1;
  timerAttachInterrupt(timer, PlatformUpdater::tick);
  timerAlarm(timer, 10000, true, 0);
  CH32RV.wdtEnable(10000);
}

#else
SandboxKitUpdater *sandboxKitPlatformUpdater() { return nullptr; }
void sandboxKitPlatformTrial(uint32_t) {}
#endif
