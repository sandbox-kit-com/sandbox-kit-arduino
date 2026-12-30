#include "Gateway.h"

namespace {
constexpr int64_t HERE_MS = 60000;
}

SandboxKitChild::Nowhere &SandboxKitChild::nowhere() {
  static Nowhere n;
  return n;
}

SandboxKitGateway::~SandboxKitGateway() {
  _device._carrier = nullptr;
  while (_children) {
    SandboxKitChild *c = _children;
    _children = c->_after;
    delete c;
  }
}

SandboxKitChild &SandboxKitGateway::child(const String &hardwareId, const char *hardware) {
  SandboxKitChild **p = &_children;
  for (; *p; p = &(*p)->_after) {
    if ((*p)->_hardwareId == hardwareId) return **p;
  }
  SandboxKitChild *c = *p = new SandboxKitChild();
  c->_hardwareId = hardwareId;
  c->_hardware = hardware;
  c->_maxRecords = _maxRecords;
  c->_millis = _device._millis;
  c->heard();
  return *c;
}

size_t SandboxKitGateway::count() const {
  size_t n = 0;
  for (SandboxKitChild *c = _children; c; c = c->_after) n++;
  return n;
}

bool SandboxKitGateway::waiting() const {
  for (SandboxKitChild *c = _children; c; c = c->_after) {
    if (c->_items) return true;
  }
  return false;
}

/// Adds "children" to the body of a sync. Returns how many lines went into it.
size_t SandboxKitGateway::fill(String &body, bool uploads) {
  size_t lines = 0;
  bool any = false;
  const size_t start = body.length();
  for (SandboxKitChild *c = _children; c; c = c->_after) {
    // What does not fit goes with the next sync.
    const bool up = uploads && c->_items && body.length() - start < SANDBOX_KIT_BATCH_BYTES;
    if (c->_items) c->heard();
    // To name one that is silent would keep it online.
    if (!up && !c->_news && c->now() - c->_heardAt > HERE_MS) continue;
    c->_news = false;
    body += any ? "," : body.length() > 1 ? ",\"children\":{" : "\"children\":{";
    any = true;
    body += sandboxKitJson(c->_hardwareId) + ":{";
    const char *comma = "";
    if (c->_hardware.length()) {
      body += "\"hardware\":" + sandboxKitJson(c->_hardware);
      comma = ",";
    }
    const String have = c->have();
    if (have.length()) {
      body += comma + have;
      comma = ",";
    }
    if (up) {
      c->_hasOffset = _device._hasOffset;
      if (c->_hasOffset) c->_offset = _device.epochMs() - c->now();
      c->takeBatch();
      body += comma + c->_batch;
      lines += c->_batchCount;
      c->_batch = String();
      c->_hasBatch = false;
    }
    body += "}";
  }
  if (any) body += "}";
  return lines;
}

void SandboxKitGateway::answered(SandboxKitJson children) {
  for (SandboxKitChild *c = _children; c; c = c->_after) {
    const SandboxKitJson j = children[c->_hardwareId.c_str()];
    if (!j) continue;
    const String error = j["error"].text();
    if (error.length()) {
      c->tell(SandboxKitDevice::ERROR, {}, error, 0, j["message"].text());
      continue;
    }
    c->_name = j["device"].text();
    c->take(j, false);
  }
}
