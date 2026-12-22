// The device token across restarts. In a file of its own: a sketch that has no device (only a
// SandboxKitSender) does not link it, nor reserve flash for it.
#include "Platform.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <Preferences.h>

namespace {
/// In NVS, with the workspace it is for: another workspace starts without one.
class PlatformStore : public SandboxKitTokenStore {
public:
  String load(const String &workspace) override {
    Preferences p;
    if (!p.begin("sandboxkit", true)) return String();
    const String token = p.getString("iot_w", "") == workspace ? p.getString("iot_token", "") : String();
    p.end();
    return token;
  }
  bool save(const String &workspace, const String &token) override {
    Preferences p;
    if (!p.begin("sandboxkit", false)) return false;
    bool ok = true;
    if (token.length() == 0) {
      p.remove("iot_token");
    } else {
      ok = p.putString("iot_w", workspace) == workspace.length() && p.putString("iot_token", token) == token.length();
    }
    p.end();
    return ok;
  }
};
PlatformStore store;
}  // namespace
SandboxKitTokenStore *sandboxKitPlatformStore() { return &store; }

#elif defined(ARDUINO_ARCH_CH32RV) && !defined(SANDBOX_KIT_NO_FLASH_STORE)
#include <ch32rv_flash.h>

namespace {
/// At the end of the code flash. Two copies written in turn: power lost while writing leaves the
/// older one. The flash wears out (10,000 times on some chips), so it is written only when the
/// token changes: at pairing, not in daily running. It is not encrypted.
struct Kept {
  uint32_t version;
  char workspace[32], token[64];
};
constexpr uint32_t VERSION = 0x534B0001;
}  // namespace
CH32RV_FLASH_STORE_DUAL(Kept, sandboxKitToken);

namespace {
class PlatformStore : public SandboxKitTokenStore {
public:
  String load(const String &workspace) override {
    Kept k;
    if (!CH32RV_FLASH_READ(sandboxKitToken, &k) || k.version != VERSION || workspace != k.workspace) return String();
    return k.token;
  }
  bool save(const String &workspace, const String &token) override {
    Kept k = {};
    if (workspace.length() >= sizeof(k.workspace) || token.length() >= sizeof(k.token)) return false;
    if (load(workspace) == token) return true;
    k.version = VERSION;
    memcpy(k.workspace, workspace.c_str(), workspace.length());
    memcpy(k.token, token.c_str(), token.length());
    return CH32RV_FLASH_WRITE(sandboxKitToken, &k);
  }
};
PlatformStore store;
}  // namespace
SandboxKitTokenStore *sandboxKitPlatformStore() { return &store; }

#else
SandboxKitTokenStore *sandboxKitPlatformStore() { return nullptr; }
#endif
