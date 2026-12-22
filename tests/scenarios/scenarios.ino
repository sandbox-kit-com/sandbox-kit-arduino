// Plays the scenarios shared by every client library (iot.json) in virtual time, on the PC.
// scenarios.h is made from iot.json by the test.
#include <SandboxKitIoT.h>
#include <map>
#include "scenarios.h"

static uint32_t clockMs;
static uint32_t clockNow() { return clockMs; }
static uint32_t noChance() { return 0; }

struct Request { String path, body, token, key; };

class Fake : public SandboxKitTransport {
public:
  std::vector<Request> requests;
  State state = IDLE;
  bool wasCut = false;
  bool post(const String &path, const String &body, const String &token, const String &key) override {
    requests.push_back({path, body, token, key});
    state = BUSY;
    wasCut = false;
    status = 0;
    retryAfter = -1;
    return true;
  }
  State poll() override { return state; }
  void cut() override { wasCut = true; state = IDLE; }
};

class Store : public SandboxKitTokenStore {
public:
  String token;
  String load(const String &) override { return token; }
  bool save(const String &, const String &t) override { token = t; return true; }
};

static String text(JsonVariantConst v) { String s; serializeJson(v, s); return s; }

/// Every value of `part` is in `whole` (lists: item by item, and the same length).
static bool contains(JsonVariantConst whole, JsonVariantConst part) {
  if (part.is<JsonArrayConst>()) {
    if (!whole.is<JsonArrayConst>() || whole.size() != part.size()) return false;
    for (size_t i = 0; i < part.size(); i++) if (!contains(whole[i], part[i])) return false;
    return true;
  }
  if (part.is<JsonObjectConst>()) {
    if (!whole.is<JsonObjectConst>()) return false;
    for (JsonPairConst p : part.as<JsonObjectConst>()) if (!contains(whole[p.key()], p.value())) return false;
    return true;
  }
  return whole == part;
}

static String play(JsonObjectConst file, JsonObjectConst scenario) {
  clockMs = 1000000;
  Fake net;
  Store store;
  SandboxKitDevice device(net);
  JsonDocument told;
  told.to<JsonArray>();
  auto tell = [&](const char *event) { JsonObject o = told.add<JsonObject>(); o["event"] = event; return o; };
  device.setClock(clockNow);
  device.setRandom(noChance);
  device.setHardwareId("aa:01");
  device.setHardware("test");
  device.setFirmwareVersion("1.0.0");
  device.setTokenStore(store);
  if (scenario["device"]["provisioning_token"]) device.setProvisioningToken(scenario["device"]["provisioning_token"].as<String>());
  if (scenario["device"]["max_records"]) device.setMaxRecords(scenario["device"]["max_records"]);
  device.onHello([&](const String &name) { tell("hello")["name"] = name; });
  device.onCommand([&](const String &id, const String &name, JsonObjectConst) { JsonObject o = tell("command"); o["id"] = id; o["name"] = name; });
  int64_t desiredVersion = 0;
  device.onDesired([&](JsonObjectConst v) { tell("desired")["value"] = v; });
  device.onConfig([&](JsonObjectConst v) { tell("config")["value"] = v; });
  device.onDeviceToken([&](const String &t) { tell("device_token")["token"] = t; });
  device.onDropped([&](size_t n, const String &why) { JsonObject o = tell("dropped"); o["count"] = n; o["reason"] = why; });
  device.onError([&](const SandboxKitError &e) { tell("error")["code"] = e.code; });
  (void)desiredVersion;

  size_t seen = 0;
  std::map<String, Request> keys;
  auto settle = [&]() { for (int i = 0; i < 4; i++) device.loop(); };
  // Every millisecond near the ends, larger steps between: what matters happens at the ends.
  auto pass = [&](uint32_t ms) {
    settle();
    while (ms > 0) {
      const uint32_t step = ms > 2000 ? 997 : 1;
      clockMs += step;
      ms -= step;
      device.loop();
    }
    settle();
  };

  int number = 0;
  for (JsonObjectConst s : scenario["steps"].as<JsonArrayConst>()) {
    const String at = "step " + String(++number) + " " + text(s) + ": ";
    if (s["call"]) {
      const String call = s["call"];
      if (call == "start") device.begin("https://example.test/v1/w/0000000000000000");
      else if (call == "send") device.send(s["channel"].as<const char *>(), s["record"].as<JsonObjectConst>());
      else if (call == "report") device.report(s["state"].as<JsonObjectConst>());
      else if (call == "result") device.result(s["id"].as<String>(), s["status"] == "done", s["result"]);
      else return at + "unknown call";
      settle();
    } else if (s["request"]) {
      settle();
      if (net.requests.size() != seen + 1) return at + "requests on the way: " + String((int)(net.requests.size() - seen));
      const Request r = net.requests[seen++];
      JsonDocument body;
      if (deserializeJson(body, r.body)) return at + "not JSON: " + r.body;
      if (r.path != s["request"].as<String>()) return at + r.path;
      if (!s["body"].isNull() && !contains(body, s["body"])) return at + "sent " + r.body;
      for (JsonVariantConst k : s["without"].as<JsonArrayConst>()) if (!body[k.as<String>()].isUnbound()) return at + "sent " + r.body;
      if (s["auth"].is<const char *>() && r.token != s["auth"].as<String>()) return at + "token " + r.token;
      if (!s["auth"].isUnbound() && s["auth"].isNull() && r.token.length()) return at + "token " + r.token;
      if (!s["key"].isUnbound() && s["key"].isNull() && r.key.length()) return at + "a key";
      if (s["key"].is<const char *>()) {
        const String label = s["key"];
        if (r.key.length() == 0) return at + "no key";
        if (keys.count(label)) {
          if (keys[label].key != r.key) return at + "another key";
        } else {
          for (auto &k : keys) if (k.second.key == r.key) return at + "a key used before";
          keys[label] = r;
        }
      }
      if (s["body_same_as"]) {
        JsonDocument first;
        deserializeJson(first, keys[s["body_same_as"].as<String>()].body);
        first.remove("have");
        body.remove("have");
        if (!(first.as<JsonVariantConst>() == body.as<JsonVariantConst>())) return at + "another body: " + r.body;
      }
    } else if (s["answer"]) {
      if (net.state != SandboxKitTransport::BUSY) return at + "nothing to answer";
      JsonDocument answer;
      if (s["answer"] == 200) answer.set(net.requests.back().path == "/hello" ? file["hello_ok"] : file["sync_ok"]);
      for (JsonPairConst p : s["body"].as<JsonObjectConst>()) answer[p.key()] = p.value();
      net.status = s["answer"];
      net.answer = text(answer);
      if (s["headers"]["Retry-After"]) net.retryAfter = s["headers"]["Retry-After"].as<String>().toInt();
      net.state = SandboxKitTransport::DONE;
      settle();
    } else if (s["lost"]) {
      net.state = SandboxKitTransport::FAILED;
      settle();
    } else if (s["cut"]) {
      // The next request may be on its way already: then the one before was given up for it.
      settle();
      if (net.requests.size() != seen + 1) return at + "not given up";
    } else if (!s["quiet"].isNull()) {
      pass(s["quiet"]);
      if (net.requests.size() != seen) return at + "sent " + net.requests[seen].path + " " + net.requests[seen].body;
    } else if (!s["pass"].isNull()) {
      pass(s["pass"]);
    } else if (s["event"]) {
      bool found = false;
      JsonDocument want;
      want.set(s);
      want.remove("version");  // the callbacks of this library do not tell it
      for (size_t i = 0; i < told.size() && !found; i++) {
        if (told[i]["event"] != s["event"]) continue;
        if (!contains(told[i], want)) return at + "told " + text(told[i]);
        told.remove(i);
        found = true;
      }
      if (!found) return at + "not told";
    } else if (s["no_event"]) {
      for (JsonVariantConst e : told.as<JsonArrayConst>()) if (e["event"] == s["no_event"]) return at + "told " + text(e);
    } else if (!s["store"].isNull()) {
      if (store.token != s["store"].as<String>()) return at + store.token;
    } else {
      return at + "unknown step";
    }
  }
  return String();
}

void setup() {
  Serial.begin(115200);
  JsonDocument file;
  const auto error = deserializeJson(file, SCENARIOS, DeserializationOption::NestingLimit(20));
  if (error) { Serial.print("FAIL JSON "); Serial.println(error.c_str()); return; }
  int passed = 0, bad = 0;
  for (JsonObjectConst s : file["scenarios"].as<JsonArrayConst>()) {
    const String why = play(file.as<JsonObjectConst>(), s);
    Serial.print(why.length() ? "FAIL " : "ok   ");
    Serial.println(s["name"].as<const char *>());
    if (why.length()) { Serial.print("     "); Serial.println(why); bad++; } else passed++;
  }
  Serial.printf("RESULT %d passed, %d failed\n", passed, bad);
}

void loop() { delay(10); }
