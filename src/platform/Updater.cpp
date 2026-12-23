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

#else
SandboxKitUpdater *sandboxKitPlatformUpdater() { return nullptr; }
void sandboxKitPlatformTrial(uint32_t) {}
#endif
