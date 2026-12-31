#include "Key.h"

namespace {
/// Keeps a short answer.
struct Text : SandboxKitSink {
  String text;
  bool take(const uint8_t *data, size_t length) override {
    if (text.length() + length > 512) return false;
    for (size_t i = 0; i < length; i++) text += (char)data[i];
    return true;
  }
};
}  // namespace

bool SandboxKitKey::begin() {
  if (!_signer) _error = "this board has no place for a key";
  else if (!_device._http) _error = "a key needs a device over a network client";
  else _error = _signer->begin();
  _device._proof = _error ? nullptr : this;
  return !_error;
}

/// The board does not know the time after a start, and a signature is good only near its time.
bool SandboxKitKey::clock() {
  if (_device._hasOffset) return true;
  SandboxKitHttp &http = *_device._http;
  const String base = http._base;
  Text got;
  http._base = String();  // the time is not in the workspace
  bool good = http.get("/v1/time", String(), got);
  http._base = base;
  const int64_t asked = _device.now();
  SandboxKitTransport::State state = SandboxKitTransport::FAILED;
  while (good && (state = http.poll()) == SandboxKitTransport::BUSY) {
    if (_device.now() - asked > 15000) {
      http.cut();
      return false;
    }
    delay(1);
  }
  if (state != SandboxKitTransport::DONE || http.status != 200) return false;
  SandboxKitJson j;
  j.at = got.text.c_str();
  j.length = got.text.length();
  const int64_t epoch = j["epoch_ms"].number();
  if (epoch <= 0) return false;
  _device._offset = epoch - (asked + _device.now()) / 2;
  return _device._hasOffset = true;
}

/// `key`: the Idempotency-Key, the last header but for what is added here.
bool SandboxKitKey::prove(String &body, String &key) {
  _introduced = _unknown;
  if (_unknown) {
    _unknown = false;
    body.remove(body.length() - 1);
    body += ",\"public_key\":" + sandboxKitJson(_signer->publicKey()) + "}";
    return true;
  }
  if (!clock()) return false;
  const String time = sandboxKitJson(_device.epochMs() / 1000);
  const String signature = _signer->sign("POST\n" + _device._http->_base + "/hello\n" + time + "\n" + _signer->sha256(body));
  if (signature.length() == 0) return false;
  // A signature is taken once, so each try is a request of its own.
  const String paper = _paper ? _paper->shown(_device.epochMs()) : String();
  _showed = paper.length() > 0;
  key = _device.nextKey() + (_showed ? "\r\nX-Device-Cert: " + paper : "\r\nX-Device-Key: " + _signer->fingerprint()) + "\r\nX-Signature-Time: " + time + "\r\nX-Signature: " + signature;
  return true;
}

bool SandboxKitKey::refused(const String &code, const String &message) {
  if (code != "bad_signature") return false;
  // The connection was cut before the answer, and the same request went again: sign another one.
  const bool replay = message.startsWith("this signature was already used") && !_replayed;
  _replayed = replay;
  if (replay) return true;
  if (_showed && (message.startsWith("no registered") || message.startsWith("the certificate") || message.startsWith("the signature"))) {
    _paper->dropped();  // ended, revoked, or of another key: with the key as before
    return true;
  }
  _unknown = message.startsWith("no registered");
  if (!_unknown) _device._hasOffset = false;  // perhaps the time was wrong: ask again
  return _unknown;
}

/// Provisioned with a key: the first hello signed with it tells the server the board has it.
bool SandboxKitKey::taken() {
  _replayed = false;
  return _introduced && _device._provisioningToken.length() > 0;
}

void SandboxKitKey::ready() {
  if (_paper) _paper->ready();
}
