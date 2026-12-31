#include "Signer.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/base64.h>
#include <mbedtls/ecp.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

namespace {

int chance(void *, unsigned char *out, size_t length) {
  esp_fill_random(out, length);
  return 0;
}

String hex(const uint8_t *data, size_t length) {
  static const char digits[] = "0123456789abcdef";
  String s;
  s.reserve(length * 2);
  for (size_t i = 0; i < length; i++) {
    s += digits[data[i] >> 4];
    s += digits[data[i] & 15];
  }
  return s;
}

/// In NVS, beside the device token. It is encrypted there only when the sketch's partitions have
/// NVS encryption turned on.
class PlatformSigner : public SandboxKitSigner {
public:
  PlatformSigner() { mbedtls_pk_init(&_key); }

  const char *begin() override {
    if (_ready) return nullptr;
    Preferences p;
    if (!p.begin("sandboxkit", false)) return "the place of the key could not be opened";
    uint8_t der[160];
    size_t length = p.getBytesLength("iot_key");
    const char *wrong = nullptr;
    if (length > 0) {
      if (length > sizeof(der) || p.getBytes("iot_key", der, length) != length || mbedtls_pk_parse_key(&_key, der, length, nullptr, 0, chance, nullptr) != 0) wrong = "the kept key cannot be read";
    } else if (mbedtls_pk_setup(&_key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) != 0 || mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(_key), chance, nullptr) != 0) {
      wrong = "the key could not be made";
    } else {
      const int n = mbedtls_pk_write_key_der(&_key, der, sizeof(der));  // at the end of the buffer
      if (n <= 0 || p.putBytes("iot_key", der + sizeof(der) - n, (size_t)n) != (size_t)n) wrong = "the key could not be saved";
    }
    memset(der, 0, sizeof(der));
    p.end();
    if (wrong) {
      mbedtls_pk_free(&_key);
      mbedtls_pk_init(&_key);
    }
    _ready = !wrong;
    return wrong;
  }

  String publicKey() override {
    unsigned char pem[256];
    return _ready && mbedtls_pk_write_pubkey_pem(&_key, pem, sizeof(pem)) == 0 ? String((const char *)pem) : String();
  }

  String fingerprint() override {
    uint8_t der[128], hash[32];
    const int n = _ready ? mbedtls_pk_write_pubkey_der(&_key, der, sizeof(der)) : 0;
    if (n <= 0 || mbedtls_sha256(der + sizeof(der) - n, (size_t)n, hash, 0) != 0) return String();
    return hex(hash, sizeof(hash));
  }

  String sha256(const String &text) override {
    uint8_t hash[32];
    mbedtls_sha256((const uint8_t *)text.c_str(), text.length(), hash, 0);
    return hex(hash, sizeof(hash));
  }

  String sign(const String &message) override {
    uint8_t hash[32], signature[MBEDTLS_PK_SIGNATURE_MAX_SIZE];
    char text[2 * MBEDTLS_PK_SIGNATURE_MAX_SIZE];
    size_t length = 0, written = 0;
    mbedtls_sha256((const uint8_t *)message.c_str(), message.length(), hash, 0);
    if (!_ready || mbedtls_pk_sign(&_key, MBEDTLS_MD_SHA256, hash, sizeof(hash), signature, sizeof(signature), &length, chance, nullptr) != 0 ||
        mbedtls_base64_encode((unsigned char *)text, sizeof(text), &written, signature, length) != 0) return String();
    text[written] = 0;
    return text;
  }

  bool keep(const String &text) override {
    Preferences p;
    if (!p.begin("sandboxkit", false)) return false;
    const bool good = p.putString("iot_cert", text) == text.length();
    p.end();
    return good;
  }

  String kept() override {
    Preferences p;
    if (!p.begin("sandboxkit", true)) return String();
    const String text = p.isKey("iot_cert") ? p.getString("iot_cert") : String();
    p.end();
    return text;
  }

private:
  mbedtls_pk_context _key;
  bool _ready = false;
};

}  // namespace

SandboxKitSigner *sandboxKitPlatformSigner() {
  static PlatformSigner signer;
  return &signer;
}

#else
SandboxKitSigner *sandboxKitPlatformSigner() { return nullptr; }
#endif
