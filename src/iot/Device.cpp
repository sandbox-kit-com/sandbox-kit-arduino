#include "Device.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_random.h>
#endif

namespace {

constexpr int WAIT_S = 25;
constexpr uint32_t TIMEOUT_MS = 15000;
constexpr int64_t SLOW_MS = 300000;
constexpr size_t LINES_AT_ONCE = 20;

uint32_t systemRandom() {
#if defined(ARDUINO_ARCH_ESP32)
  return esp_random();
#elif defined(ARDUINO_ARCH_CH32RV)
  return ch32rv_random();
#else
  return ((uint32_t)random(0x10000) << 16 | (uint32_t)random(0x10000)) ^ (uint32_t)micros();
#endif
}

uint32_t systemMillis() { return millis(); }

/// "2026-12-18T09:10:00.000Z" as epoch milliseconds; 0 when it is not one.
int64_t epochOf(const String &iso) {
  int part[6] = {0, 0, 0, 0, 0, 0}, n = 0;
  for (unsigned int i = 0; i < iso.length() && n < 6; i++) {
    const char c = iso.charAt(i);
    if (c >= '0' && c <= '9') part[n] = part[n] * 10 + (c - '0');
    else n++;
  }
  if (n < 6) return 0;
  // Days from civil (proleptic Gregorian).
  const int mo = part[1], y = part[0] - (mo <= 2);
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + part[2] - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return ((int64_t)(era * 146097 + doe - 719468) * 86400 + part[3] * 3600 + part[4] * 60 + part[5]) * 1000;
}

#if defined(ARDUINO_ARCH_ESP32)
/// The device token in NVS, with the workspace it is for: another workspace starts without one.
class PreferencesStore : public SandboxKitTokenStore {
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
PreferencesStore preferencesStore;
#endif

}  // namespace

SandboxKitDevice::SandboxKitDevice(Client &client) : _http(new SandboxKitHttp(client)), _transport(_http) {}
SandboxKitDevice::SandboxKitDevice(SandboxKitTransport &transport) : _transport(&transport) {}
SandboxKitDevice::~SandboxKitDevice() {
  stop();
  while (_items) { Item *i = _items; _items = i->next; delete i; }
  while (_handlers) { Handler *h = _handlers; _handlers = h->next; delete h; }
  delete _http;
}

/// Adds a handler at the end: they are told in the order they were registered.
void SandboxKitDevice::on(Handler *handler) {
  Handler **p = &_handlers;
  while (*p) p = &(*p)->next;
  *p = handler;
}

bool SandboxKitDevice::tell(News news, SandboxKitJson json, const String &text, int64_t number, const String &more) {
  bool told = false;
  for (Handler *h = _handlers; h; h = h->next) {
    if (h->news != news) continue;
    h->tell(*this, json, text, number, more);
    told = true;
    if (news == COMMANDS) break;  // the first one gives them out to all of them
  }
  return told;
}

/// Each command to the first handler that takes it. Handed over again after a lost answer, a
/// command the device had already is left out: each runs once.
void SandboxKitDevice::giveOut(Handler *first, SandboxKitJson commands, int64_t had) {
  SandboxKitJson c;
  while (commands.next(c)) {
    if (c["id"].number() <= had) continue;
    // Those with a name first, whatever the order they were registered in.
    for (Handler *h = first; h; h = h->next) {
      if (h->news == COMMANDS && h->command(*this, c)) break;
    }
  }
}

int64_t SandboxKitDevice::now() {
  const uint32_t t = _millis ? _millis() : systemMillis();
  if (t < _lastMillis) _wrapped += (int64_t)1 << 32;  // millis() starts over after 49.7 days
  _lastMillis = t;
  return _wrapped + t;
}

int64_t SandboxKitDevice::epochMs() { return _hasOffset ? now() + _offset : 0; }

void SandboxKitDevice::setDeviceToken(const String &token) {
  _deviceToken = token;
  if (!_running) return;
  if (_store && !_store->save(_workspace, token)) tell(ERROR, {}, "store", 0, "the device token could not be saved");
  _temporary = String();
  _helloKey = String();
  _nextAt = _notBefore = now();
}

bool SandboxKitDevice::begin(const String &url) {
  int id = url.indexOf("/v1/w/");
  if (id < 0) return false;
  _workspace = url.substring(id + 6);
  while (_workspace.endsWith("/")) _workspace.remove(_workspace.length() - 1);
  if (_workspace.length() == 0 || (_http && !_http->setUrl(url))) return false;
#if defined(ARDUINO_ARCH_ESP32)
  if (_hardwareId.length() == 0) {
    uint8_t mac[6];
    char text[18];
    esp_efuse_mac_get_default(mac);
    snprintf(text, sizeof(text), "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    _hardwareId = text;
  }
  if (_hardware.length() == 0) {
    _hardware = CONFIG_IDF_TARGET;  // esp32s3 -> esp32-s3
    if (_hardware.length() > 5) _hardware = _hardware.substring(0, 5) + "-" + _hardware.substring(5);
  }
  if (!_store) _store = &preferencesStore;
#endif
  if (_hardwareId.length() == 0) return false;
  if (_store) {
    const String kept = _store->load(_workspace);
    if (kept.length()) _deviceToken = kept;
  }
  if (_keyBase.length() == 0) {
    uint32_t (*next)() = _random ? _random : systemRandom;
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 4; i++) {
      uint32_t r = next();
      for (int k = 0; k < 8; k++, r >>= 4) _keyBase += hex[r & 15];
    }
  }
  _running = true;
  _phase = IDLE;
  _nextAt = _notBefore = now();
  return true;
}

void SandboxKitDevice::stop() {
  if (inFlight()) _transport->cut();
  _running = false;
  _phase = STOPPED;
}

bool SandboxKitDevice::flush(uint32_t timeoutMs) {
  const int64_t end = now() + timeoutMs;
  while (_running && (hasUploads() || _temporary.length() == 0) && now() < end) {
    loop();
    delay(1);
  }
  return !hasUploads();
}

// ---- Queueing --------------------------------------------------------------------------------

void SandboxKitDevice::add(Section section, const char *key, const String &json, bool timed) {
  Item **p = &_items;
  while (*p) {
    // A newer value of the same key replaces the older one.
    if ((section == REPORTED || section == INFO || section == ACTIVE) && (*p)->section == section && (*p)->key == key) {
      Item *old = *p;
      *p = old->next;
      delete old;
      continue;
    }
    p = &(*p)->next;
  }
  *p = new Item{nullptr, section, timed, false, now(), String(key), json};
  if (section != RECORDS || ++_records <= _maxRecords) return;
  for (p = &_items; *p; p = &(*p)->next) {
    if ((*p)->section != RECORDS) continue;
    Item *old = *p;
    *p = old->next;
    delete old;
    _records--;
    tell(DROPPED, {}, "too_many", 1);
    return;
  }
}

void SandboxKitDevice::resultJson(const String &id, bool done, const String &json) {
  String line = "{" + member("id", id) + "," + member("status", done ? "done" : "failed");
  if (json.length()) line += ",\"result\":" + json;
  add(RESULTS, "", line + "}");
}

int64_t SandboxKitDevice::uploadAt() const {
  const int64_t at = _lastUploadAt + _batchMs;
  return at > _notBefore ? at : _notBefore;
}

// ---- The loop --------------------------------------------------------------------------------

void SandboxKitDevice::loop() {
  if (!_running) return;
  const int64_t t = now();
  if (inFlight()) {
    switch (_transport->poll()) {
      case SandboxKitTransport::DONE:
        answered();
        break;
      case SandboxKitTransport::FAILED:
        failed(0, "network", "no answer: the connection was lost", -1);
        break;
      default:
        if (_phase == WAITING && hasUploads() && uploadAt() <= t) {
          // Something to say: end the wait. It carries no uploads, so nothing is in doubt.
          _transport->cut();
          _phase = IDLE;
          _nextAt = t;
        } else if (t - _startedAt > TIMEOUT_MS + (_phase == WAITING ? WAIT_S * 1000 : 0)) {
          _transport->cut();
          failed(0, "timeout", "no answer in time", -1);
        }
    }
  }
  if (_running && !inFlight()) turn();
}

void SandboxKitDevice::turn() {
  const int64_t t = now();
  const bool uploads = hasUploads();
  int64_t at = _nextAt;
  if (uploads && uploadAt() < at) at = uploadAt();
  if (t < at || t < _notBefore) return;
  // A hello shortly before the temporary token ends saves a refused request.
  if (_temporary.length() == 0 || t >= _temporaryEndsAt) sayHello();
  else sync(!uploads && _wait);
}

String SandboxKitDevice::have() const {
  if (_haveDesired < 0 && _haveConfig < 0 && _haveCommands < 0) return String();
  String s = "\"have\":{";
  if (_haveDesired >= 0) s += "\"desired\":" + sandboxKitJson(_haveDesired) + ",";
  if (_haveConfig >= 0) s += "\"config\":" + sandboxKitJson(_haveConfig) + ",";
  if (_haveCommands >= 0) s += "\"commands\":" + sandboxKitJson(_haveCommands) + ",";
  s.setCharAt(s.length() - 1, '}');
  return s;
}

String SandboxKitDevice::nextKey() { return _keyBase + "-" + sandboxKitJson(++_keys); }

void SandboxKitDevice::sayHello() {
  String body = "{" + member("hardware_id", _hardwareId);
  if (_hardware.length()) body += "," + member("hardware", _hardware);
  if (_firmwareVersion.length()) body += "," + member("firmware_version", _firmwareVersion);
  if (_deviceToken.length() == 0 && _provisioningToken.length()) body += "," + member("provisioning_token", _provisioningToken);
  const String h = have();
  if (h.length()) body += "," + h;
  body += "}";
  _temporary = String();
  // Sent again with the same key, a hello whose answer was lost gives the same answer.
  if (_helloKey.length() == 0) _helloKey = nextKey();
  _phase = HELLO;
  _startedAt = now();
  if (!_transport->post("/hello", body, _deviceToken, _helloKey)) failed(0, "network", "could not connect", -1);
}

void SandboxKitDevice::sync(bool wait) {
  if (!_hasBatch && hasUploads()) takeBatch();
  String body = "{" + (_hasBatch ? _batch : String());
  // Uploads never wait: a wait that is cut then has nothing that could have been taken or not.
  if (wait && !_hasBatch) body += "\"can_wait\":" + sandboxKitJson(WAIT_S);
  const String h = have();
  if (h.length()) {
    if (body.length() > 1) body += ",";
    body += h;
  }
  body += "}";
  _phase = wait && !_hasBatch ? WAITING : SYNC;
  _startedAt = now();
  if (!_transport->post("/sync", body, _temporary, _hasBatch ? _batchKey : String())) failed(0, "network", "could not connect", -1);
}

/// Moves what is queued into one request.
void SandboxKitDevice::takeBatch() {
  static const struct { const char *name, *open, *close; uint8_t most; } FORM[SECTIONS] = {
    {"records", "{", "}", 255},          {"reported", "{", "}", 255},        {"info", "{", "}", 255},
    {"logs", "[", "]", LINES_AT_ONCE},   {"events", "[", "]", LINES_AT_ONCE}, {"results", "[", "]", LINES_AT_ONCE},
    {"firmware_status", "", "", 1},      {"active", "", "", 1},
  };
  _batch = String();
  _batchCount = 0;
  for (uint8_t section = 0; section < SECTIONS; section++) {
    // How many go now, in their order...
    size_t left = 0, bytes = 0;
    for (Item *i = _items; i && left < FORM[section].most && bytes < SANDBOX_KIT_BATCH_BYTES; i = i->next) {
      if (i->section != section) continue;
      i->now = true;
      left++;
      bytes += i->json.length() + 24;
    }
    if (left == 0) continue;
    if (section == RECORDS || section == LOGS || section == EVENTS || section == RESULTS) _batchCount += left;
    if (_batch.length()) _batch += ",";
    _batch += "\"";
    _batch += FORM[section].name;
    _batch += "\":";
    _batch += FORM[section].open;
    // ... then channel by channel for records, as the request groups them; one round for the others.
    bool firstRound = true;
    while (left > 0) {
      String channel;
      bool first = true;
      for (Item **p = &_items; *p;) {
        Item *i = *p;
        if (!i->now || (section == RECORDS && !first && i->key != channel)) {
          p = &i->next;
          continue;
        }
        if (first && section == RECORDS) {
          channel = i->key;
          if (!firstRound) _batch += ",";
          _batch += sandboxKitJson(channel) + ":[";
        }
        if (!first) _batch += ",";
        first = false;
        if (section == RECORDS && !i->timed && _hasOffset) {
          _batch += i->json.substring(0, i->json.length() - 1);
          _batch += ",\"time\":" + sandboxKitJson(i->at + _offset) + "}";
        } else {
          _batch += i->json;
        }
        *p = i->next;
        delete i;
        left--;
        if (section == RECORDS) _records--;
      }
      if (section == RECORDS) _batch += "]";
      firstRound = false;
    }
    _batch += FORM[section].close;
  }
  _batchKey = nextKey();
  _hasBatch = true;
}

// ---- Answers ---------------------------------------------------------------------------------

void SandboxKitDevice::answered() {
  const int status = _transport->status;
  const String answer = std::move(_transport->answer);
  _transport->answer = String();
  SandboxKitJson j;
  j.at = answer.c_str();
  j.length = answer.length();
  const bool good = status >= 200 && status < 300;
  if (!good || !j["ok"]) {
    // A success that is not JSON did not come from the API (a captive portal, a proxy).
    const String code = j["error"].text(), message = j["message"].text();
    failed(good ? 0 : status, code.length() ? code : String("not_json"), message, _transport->retryAfter);
    return;
  }
  const Phase phase = _phase;
  _phase = IDLE;
  _failures = 0;
  if (phase == HELLO) {
    helloAnswered(j);
    return;
  }
  _refusals = 0;
  if (_hasBatch) {
    _lastUploadAt = now();
    _hasBatch = false;
    _batch = String();
  }
  take(j, phase == WAITING);
}

void SandboxKitDevice::helloAnswered(SandboxKitJson j) {
  const int64_t t = now();
  _helloKey = String();
  _temporary = j["temporary_token"].text();
  _name = j["device"].text();
  _authentication = j["authentication"].text();
  const int64_t epoch = j["epoch_ms"].number();
  if (epoch > 0) {
    _offset = epoch - (_startedAt + t) / 2;
    _hasOffset = true;
  }
  const int64_t ends = epochOf(j["expires"].text()) - epoch;
  _temporaryEndsAt = epoch > 0 && ends > 0 ? t + (ends > 30000 ? ends - 15000 : ends / 2) : INT64_MAX;
  bool again = false;
  const String token = j["device_token"].text();
  if (token.length()) {
    // Saved first, used after: saying hello with it tells the server it was kept.
    if (_store && !_store->save(_workspace, token)) {
      tell(ERROR, {}, "store", 0, "the device token could not be saved");
    } else {
      _deviceToken = token;
      _temporary = String();
      again = true;
      tell(TOKEN, {}, token);
    }
  }
  tell(SAID_HELLO, {}, _name);
  take(j, false);
  if (again) _nextAt = t;
}

/// What came down, and when to come back.
void SandboxKitDevice::take(SandboxKitJson j, bool waited) {
  const int64_t t = now();
  const SandboxKitJson desired = j["desired"], config = j["config"], commands = j["commands"], load = j["load"];
  SandboxKitJson first;
  const bool active = j["active_until"] || j["always_active"].is("true");
  // Active: wait for the next instruction at once. "load" says the server takes no waits now.
  int64_t delay = active && !waited && _wait && !load ? 0 : jitter(j["next_sync"].number(60) * 1000);
  if (waited && delay == 0 && !desired && !config && !commands.next(first)) delay = 250;
  _nextAt = t + delay;
  // A busy server stretches the interval; uploads keep to it too, and go up together then.
  if (load.is("\"busy\"") || load.is("\"overloaded\"")) _notBefore = _nextAt;

  if (desired) {
    _haveDesired = desired["version"].number();
    tell(DESIRED, desired["value"]);
  }
  if (config) {
    _haveConfig = config["version"].number();
    tell(CONFIG, config["value"]);
  }
  const int64_t had = _haveCommands, last = j["last_command"].number(-1);
  if (last > had) _haveCommands = last;
  tell(COMMANDS, commands, String(), had);
  const SandboxKitJson firmware = j["firmware"], inner = firmware["firmware"];
  if (firmware) tell(FIRMWARE_NEWS, inner.isObject() ? inner : firmware);
}

/// What to do after a failure. Nothing queued is lost, except what the server refuses for good.
void SandboxKitDevice::failed(int status, const String &code, const String &message, long retryAfter) {
  const int64_t t = now();
  const Phase phase = _phase;
  _phase = IDLE;
  if (status == 401 && phase != HELLO) {
    // The temporary token ended: hello, then the same batch again. When that keeps happening,
    // another device is saying hello with this hardware ID; do not fight at full speed.
    _temporary = String();
    _nextAt = t;
    _notBefore = ++_refusals > 2 ? t + backoff() : t;
  } else if (status == 401 && code == "unknown_token" && _deviceToken.length() && _provisioningToken.length()) {
    _deviceToken = String();
    _helloKey = String();
    _notBefore = _nextAt = t;
  } else if (status == 401 || status == 403) {
    // Someone has to change something on the screen first.
    _temporary = String();
    _helloKey = String();
    _notBefore = t + SLOW_MS;
  } else if (status == 404) {
    _running = false;
    _phase = STOPPED;
  } else if (status == 0 || status == 429 || status >= 500) {
    const int64_t wait = backoff();
    _notBefore = t + (retryAfter > 0 ? jitter((int64_t)retryAfter * 1000) : wait);
  } else {
    // Refused for what it says: the same again would be refused again.
    if (_hasBatch) {
      _hasBatch = false;
      _batch = String();
      tell(DROPPED, {}, code, (int64_t)_batchCount);
    }
    _helloKey = String();
    _notBefore = t + backoff();
  }
  tell(ERROR, {}, code, status, message);
}

/// 1 s, 2 s, 4 s ... up to 5 minutes, spread so that many devices do not come back together.
int64_t SandboxKitDevice::backoff() {
  const int64_t ms = _failures < 9 ? (int64_t)1000 << _failures : SLOW_MS;
  if (_failures < 9) _failures++;
  return jitter(ms < SLOW_MS ? ms : SLOW_MS);
}

int64_t SandboxKitDevice::jitter(int64_t ms) {
  const uint32_t r = (_random ? _random : systemRandom)() % 1000;
  return ms + ms * r / 5000;
}
