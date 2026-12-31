#include "Certificate.h"

namespace {

constexpr int64_t QUIET_MS = 15000;
const char DIGITS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/// Binary in a String, as signing takes one.
void add(String &to, const String &more) {
  for (unsigned int i = 0; i < more.length(); i++) to += more[i];
}

String binary(const uint8_t *data, size_t length) {
  String s;
  s.reserve(length);
  for (size_t i = 0; i < length; i++) s += (char)data[i];
  return s;
}

String der(uint8_t tag, const String &content) {
  const unsigned int n = content.length();
  String s;
  s.reserve(n + 4);
  s += (char)tag;
  if (n > 255) {
    s += (char)0x82;
    s += (char)(n >> 8);
  } else if (n > 127) {
    s += (char)0x81;
  }
  s += (char)(n & 255);
  add(s, content);
  return s;
}

/// Base64, without what is not of it (line ends, the first and last line of a PEM).
String decoded(const String &text) {
  String out;
  uint32_t bits = 0;
  int have = 0;
  for (unsigned int i = 0; i < text.length() && text[i] != '='; i++) {
    if (text[i] == '-') {  // -----BEGIN ...-----
      while (i < text.length() && text[i] != '\n') i++;
      continue;
    }
    const char *at = strchr(DIGITS, text[i]);
    if (!at || !*at) continue;
    bits = bits << 6 | (uint32_t)(at - DIGITS);
    if ((have += 6) >= 8) out += (char)(bits >> (have -= 8) & 255);
  }
  return out;
}

String encoded(const String &data) {
  String out;
  out.reserve(data.length() * 4 / 3 + data.length() / 48 + 8);
  for (unsigned int i = 0; i < data.length(); i += 3) {
    uint32_t bits = 0;
    for (unsigned int k = 0; k < 3; k++) bits = bits << 8 | (i + k < data.length() ? (uint8_t)data[i + k] : 0);
    for (unsigned int k = 0; k < 4; k++) out += i + k <= data.length() ? DIGITS[bits >> (18 - 6 * k) & 63] : '=';
    if (i % 48 == 45 || i + 3 >= data.length()) out += '\n';
  }
  return out;
}

}  // namespace

bool SandboxKitCertificate::begin() {
  if (_key._error || !_key._signer || _key._device._proof != &_key) return false;
  _key._paper = this;
  // Fingerprint, from and until: the board needs no more of it, and the server has the rest.
  const String kept = _key._signer->kept();
  const int one = kept.indexOf(' '), two = kept.indexOf(' ', one + 1);
  if (one == 64 && two > one) {
    _fingerprint = kept.substring(0, one);
    _from = strtoll(kept.substring(one + 1, two).c_str(), nullptr, 10);
    _to = strtoll(kept.c_str() + two + 1, nullptr, 10);
  }
  return true;
}

String SandboxKitCertificate::shown(int64_t now) {
  return now >= _from && now < _to ? _fingerprint : String();
}

void SandboxKitCertificate::dropped() {
  _fingerprint = String();
  _from = _to = 0;
}

/// A CSR (PEM) for the key.
String SandboxKitCertificate::request() {
  static const uint8_t COMMON_NAME[] = {0x06, 0x03, 0x55, 0x04, 0x03}, VERSION[] = {0x02, 0x01, 0x00}, NOTHING[] = {0xA0, 0x00},
                       ECDSA_SHA256[] = {0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02};
  String name = binary(COMMON_NAME, sizeof(COMMON_NAME));
  add(name, der(0x0C, _key._device._name));
  String asked = binary(VERSION, sizeof(VERSION));
  add(asked, der(0x30, der(0x31, der(0x30, name))));
  add(asked, decoded(_key._signer->publicKey()));
  add(asked, binary(NOTHING, sizeof(NOTHING)));
  asked = der(0x30, asked);
  const String signature = decoded(_key._signer->sign(asked));
  if (signature.length() == 0) return String();
  String bits = binary(NOTHING + 1, 1);
  add(bits, signature);
  add(asked, der(0x30, binary(ECDSA_SHA256, sizeof(ECDSA_SHA256))));
  add(asked, der(0x03, bits));
  return "-----BEGIN CERTIFICATE REQUEST-----\n" + encoded(der(0x30, asked)) + "-----END CERTIFICATE REQUEST-----\n";
}

bool SandboxKitCertificate::failed(int status, const char *code, const String &message) {
  _key._device.tell(SandboxKitDevice::ERROR, {}, code, status, message.c_str());
  return false;
}

/// After a hello: asks for a certificate when it is time. The device stands still meanwhile. A
/// failure leaves everything as it was, until the next hello.
void SandboxKitCertificate::ready() {
  SandboxKitDevice &d = _key._device;
  if (!d._temporary.length() || d._authentication == "none") return;
  if (_fingerprint.length() && d.epochMs() < _from + (_to - _from) / 3 * 2) return;
  const String csr = request();
  if (!csr.length()) {
    failed(0, "certificate", "the request could not be signed");
    return;
  }
  SandboxKitHttp &http = *d._http;
  bool good = http.post("/device/certificate", "{\"csr\":" + sandboxKitJson(csr) + "}", d._temporary, d.nextKey());
  const int64_t since = d.now();
  SandboxKitTransport::State state = SandboxKitTransport::FAILED;
  while (good && (state = http.poll()) == SandboxKitTransport::BUSY) {
    if (d.now() - since > QUIET_MS) {
      http.cut();
      break;
    }
    delay(1);
  }
  if (state != SandboxKitTransport::DONE) {
    failed(0, "network", "no answer to the request for a certificate");
    return;
  }
  const String answer = std::move(http.answer);
  http.answer = String();
  const SandboxKitJson j{answer.c_str(), answer.length()};
  const String fingerprint = j["fingerprint"].text();
  if (http.status != 201 || fingerprint.length() != 64) {
    const String code = j["error"].text();
    failed(http.status, code.length() ? code.c_str() : "not_json", j["message"].text());
    return;
  }
  _fingerprint = fingerprint;
  _from = SandboxKitDevice::epochOf(j["not_before"].text());
  _to = SandboxKitDevice::epochOf(j["expires"].text());
  // Used even when it cannot be kept: then one is asked for at each start, not at each hello.
  if (!_key._signer->keep(_fingerprint + " " + sandboxKitJson(_from) + " " + sandboxKitJson(_to))) failed(0, "certificate", "the certificate could not be kept");
}
