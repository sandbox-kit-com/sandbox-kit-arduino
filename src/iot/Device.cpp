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
constexpr size_t BATCH_BYTES = 6000;  // records in one request, so that the body fits in memory
constexpr size_t LINES_AT_ONCE = 20;

uint32_t systemRandom() {
#if defined(ARDUINO_ARCH_ESP32)
  return esp_random();
#else
  return ((uint32_t)random(0x10000) << 16 | (uint32_t)random(0x10000)) ^ (uint32_t)micros();
#endif
}

uint32_t systemMillis() { return millis(); }

/// "2026-12-18T09:10:00.000Z" as epoch milliseconds; 0 when it is not one.
int64_t epochOf(const char *iso) {
  int y, mo, d, h, mi, s;
  if (iso == nullptr || sscanf(iso, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return 0;
  // Days from civil (proleptic Gregorian).
  y -= mo <= 2;
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return ((int64_t)(era * 146097 + doe - 719468) * 86400 + h * 3600 + mi * 60 + s) * 1000;
}

String quoted(const String &text) {
  JsonDocument d;
  d.set(text);
  String out;
  serializeJson(d, out);
  return out;
}

String number(int64_t n) {
  char buffer[24];
  char *p = buffer + sizeof(buffer);
  *--p = 0;
  const bool minus = n < 0;
  uint64_t u = minus ? (uint64_t)-n : (uint64_t)n;
  do { *--p = (char)('0' + u % 10); u /= 10; } while (u);
  if (minus) *--p = '-';
  return String(p);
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
SandboxKitDevice::~SandboxKitDevice() { delete _http; }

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
  if (_store && !_store->save(_workspace, token) && _onError) _onError({0, "store", "the device token could not be saved"});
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
    // Not String(n, 36): the ESP32 core gives an empty string for that base.
    char text[9];
    for (int i = 0; i < 4; i++) {
      snprintf(text, sizeof(text), "%08lx", (unsigned long)next());
      _keyBase += text;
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

void SandboxKitDevice::send(const char *channel, JsonObjectConst record) {
  Record r{String(channel), now(), String(), !record["time"].isNull()};
  serializeJson(record, r.json);
  if (r.json.length() < 3) return;  // nothing in it
  _records.push_back(std::move(r));
  if (_records.size() > _maxRecords) {
    _records.pop_front();
    if (_onDropped) _onDropped(1, "too_many");
  }
}

void SandboxKitDevice::report(JsonObjectConst state) {
  for (JsonPairConst p : state) _reported[p.key()] = p.value();
  _hasReported = true;
}

void SandboxKitDevice::event(const char *type, JsonObjectConst data, const char *level) {
  JsonDocument d;
  d["type"] = type;
  d["level"] = level;
  if (!data.isNull()) d["data"] = data;
  String line;
  serializeJson(d, line);
  _events.push_back(line);
}

void SandboxKitDevice::log(const String &message, const char *level) {
  _logs.push_back("{\"level\":" + quoted(level) + ",\"message\":" + quoted(message) + "}");
}

void SandboxKitDevice::result(const String &id, bool done, JsonObjectConst result) {
  String line = "{\"id\":" + quoted(id) + ",\"status\":\"" + (done ? "done" : "failed") + "\"";
  if (!result.isNull()) {
    String json;
    serializeJson(result, json);
    line += ",\"result\":" + json;
  }
  _results.push_back(line + "}");
}

void SandboxKitDevice::firmwareStatus(const char *status, const char *version, const char *message) {
  String line = "{\"status\":" + quoted(status) + ",\"version\":" + quoted(version);
  if (message) line += ",\"message\":" + quoted(message);
  _firmware.push_back(line + "}");
}

bool SandboxKitDevice::hasUploads() const {
  return _hasBatch || _hasReported || _hasInfo || _active || !_records.empty() || !_logs.empty() || !_events.empty() || !_results.empty() || !_firmware.empty();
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
  if (_haveDesired >= 0) s += "\"desired\":" + number(_haveDesired) + ",";
  if (_haveConfig >= 0) s += "\"config\":" + number(_haveConfig) + ",";
  if (_haveCommands >= 0) s += "\"commands\":" + number(_haveCommands) + ",";
  s.setCharAt(s.length() - 1, '}');
  return s;
}

String SandboxKitDevice::nextKey() { return _keyBase + "-" + String((unsigned long)++_keys); }

void SandboxKitDevice::sayHello() {
  String body = "{\"hardware_id\":" + quoted(_hardwareId);
  if (_hardware.length()) body += ",\"hardware\":" + quoted(_hardware);
  if (_firmwareVersion.length()) body += ",\"firmware_version\":" + quoted(_firmwareVersion);
  if (_deviceToken.length() == 0 && _provisioningToken.length()) body += ",\"provisioning_token\":" + quoted(_provisioningToken);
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
  if (wait && !_hasBatch) body += "\"can_wait\":" + String(WAIT_S);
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

void SandboxKitDevice::append(String &body, const char *name, std::vector<String> &lines) {
  if (lines.empty()) return;
  if (body.length()) body += ",";
  body += "\"";
  body += name;
  body += "\":[";
  const size_t n = lines.size() < LINES_AT_ONCE ? lines.size() : LINES_AT_ONCE;
  for (size_t i = 0; i < n; i++) {
    if (i) body += ",";
    body += lines[i];
  }
  lines.erase(lines.begin(), lines.begin() + n);
  body += "]";
  _batchCount += n;
}

/// Moves what is queued into one request.
void SandboxKitDevice::takeBatch() {
  String body;
  _batchCount = 0;
  if (!_records.empty()) {
    // How many go now, in order; then channel by channel, as the request groups them.
    size_t n = 0, bytes = 0;
    while (n < _records.size() && (n == 0 || bytes + _records[n].json.length() < BATCH_BYTES)) bytes += _records[n++].json.length() + 24;
    body.reserve(bytes + 256);
    body += "\"records\":{";
    std::vector<bool> done(n, false);
    for (size_t i = 0; i < n; i++) {
      if (done[i]) continue;
      if (i) body += ",";
      body += quoted(_records[i].channel) + ":[";
      for (size_t k = i; k < n; k++) {
        if (done[k] || _records[k].channel != _records[i].channel) continue;
        if (k != i) body += ",";
        const Record &r = _records[k];
        if (r.timed || !_hasOffset) {
          body += r.json;
        } else {
          body += r.json.substring(0, r.json.length() - 1);
          body += ",\"time\":";
          body += number(r.at + _offset);
          body += "}";
        }
        done[k] = true;
      }
      body += "]";
    }
    body += "}";
    _records.erase(_records.begin(), _records.begin() + n);
    _batchCount += n;
  }
  auto object = [&body](const char *name, JsonDocument &d, bool &has) {
    if (!has) return;
    if (body.length()) body += ",";
    String json;
    serializeJson(d, json);
    body += String("\"") + name + "\":" + (d.isNull() ? String("{}") : json);
    d.clear();
    has = false;
  };
  object("reported", _reported, _hasReported);
  object("info", _info, _hasInfo);
  append(body, "logs", _logs);
  append(body, "events", _events);
  append(body, "results", _results);
  if (!_firmware.empty()) {
    if (body.length()) body += ",";
    body += "\"firmware_status\":" + _firmware.front();
    _firmware.erase(_firmware.begin());
  }
  if (_active) {
    if (body.length()) body += ",";
    body += "\"active\":true";
    _active = false;
  }
  _batch = body;
  _batchKey = nextKey();
  _hasBatch = true;
}

// ---- Answers ---------------------------------------------------------------------------------

void SandboxKitDevice::answered() {
  JsonDocument d;
  const int status = _transport->status;
  const bool json = !deserializeJson(d, _transport->answer) && d.is<JsonObjectConst>();
  _transport->answer = String();
  JsonObjectConst j = d.as<JsonObjectConst>();
  if (status < 200 || status >= 300 || !json) {
    // A success that is not JSON did not come from the API (a captive portal, a proxy).
    const char *code = j["error"], *message = j["message"];
    failed(status >= 200 && status < 300 ? 0 : status, code ? code : "not_json", message ? String(message) : "HTTP " + String(status), _transport->retryAfter);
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

void SandboxKitDevice::helloAnswered(JsonObjectConst j) {
  const int64_t t = now();
  _helloKey = String();
  _temporary = j["temporary_token"].as<String>();
  _name = j["device"].as<String>();
  _authentication = j["authentication"].as<String>();
  const int64_t epoch = j["epoch_ms"] | (int64_t)0;
  if (epoch > 0) {
    _offset = epoch - (_startedAt + t) / 2;
    _hasOffset = true;
  }
  const int64_t ends = epochOf(j["expires"]) - epoch;
  _temporaryEndsAt = epoch > 0 && ends > 0 ? t + (ends > 30000 ? ends - 15000 : ends / 2) : INT64_MAX;
  bool again = false;
  const char *token = j["device_token"];
  if (token) {
    // Saved first, used after: saying hello with it tells the server it was kept.
    if (_store && !_store->save(_workspace, token)) {
      if (_onError) _onError({0, "store", "the device token could not be saved"});
    } else {
      _deviceToken = token;
      _temporary = String();
      again = true;
      if (_onDeviceToken) _onDeviceToken(_deviceToken);
    }
  }
  if (_onHello) _onHello(_name);
  take(j, false);
  if (again) _nextAt = t;
}

/// What came down, and when to come back.
void SandboxKitDevice::take(JsonObjectConst j, bool waited) {
  const int64_t t = now();
  JsonObjectConst desired = j["desired"], config = j["config"];
  JsonArrayConst commands = j["commands"];
  const char *load = j["load"];
  const bool active = !j["active_until"].isNull() || (j["always_active"] | false);
  // Active: wait for the next instruction at once. "load" says the server takes no waits now.
  int64_t delay = active && !waited && _wait && !load ? 0 : jitter((int64_t)(j["next_sync"] | 60) * 1000);
  if (waited && delay == 0 && desired.isNull() && config.isNull() && commands.size() == 0) delay = 250;
  _nextAt = t + delay;
  // A busy server stretches the interval; uploads keep to it too, and go up together then.
  if (load && (!strcmp(load, "busy") || !strcmp(load, "overloaded"))) _notBefore = _nextAt;

  if (!desired.isNull()) {
    _haveDesired = desired["version"] | (int64_t)0;
    if (_onDesired) _onDesired(desired["value"]);
  }
  if (!config.isNull()) {
    _haveConfig = config["version"] | (int64_t)0;
    if (_onConfig) _onConfig(config["value"]);
  }
  const int64_t got = _haveCommands;
  const int64_t last = j["last_command"] | (int64_t)-1;
  if (last > _haveCommands) _haveCommands = last;
  // Handed over again after a lost answer: each command runs once.
  for (JsonObjectConst c : commands) {
    if (atoll(c["id"] | "0") > got) command(c);
  }
  JsonObjectConst firmware = j["firmware"];
  if (!firmware.isNull() && _onFirmware) _onFirmware(firmware["firmware"].is<JsonObjectConst>() ? firmware["firmware"].as<JsonObjectConst>() : firmware);
}

void SandboxKitDevice::command(JsonObjectConst c) {
  const String id = c["id"].as<String>(), name = c["name"].as<String>();
  for (auto &h : _handlers) {
    if (h.first != name) continue;
    JsonDocument out;
    const bool done = h.second(c["args"], out.to<JsonObject>());
    if (c["needs_result"] | true) result(id, done, out.as<JsonObjectConst>());
    return;
  }
  if (_onCommand) _onCommand(id, name, c["args"]);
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
      if (_onDropped) _onDropped(_batchCount, code);
    }
    _helloKey = String();
    _notBefore = t + backoff();
  }
  if (_onError) _onError({status, code, message});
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
