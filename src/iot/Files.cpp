#include "Files.h"

namespace {

constexpr int TRIES = 3;
constexpr int64_t QUIET_MS = 15000;  // nothing arrives any more
constexpr int64_t READY_MS = 60000;  // to have the connection free, and a token
constexpr size_t PIECE = 1024;

const char *typeOf(const char *name) {
  static const struct { const char *end, *type; } TYPES[] = {
    {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".png", "image/png"}, {".gif", "image/gif"}, {".webp", "image/webp"},
    {".json", "application/json"}, {".txt", "text/plain"}, {".csv", "text/csv"}, {".html", "text/html"},
    {".pdf", "application/pdf"}, {".wav", "audio/wav"}, {".mp3", "audio/mpeg"},
  };
  String s(name);
  s.toLowerCase();
  for (const auto &t : TYPES) {
    if (s.endsWith(t.end)) return t.type;
  }
  return "application/octet-stream";
}

/// A header takes ASCII; JSON can say the rest with \u.
String ascii(const String &text) {
  String out;
  char hex[12];
  for (const uint8_t *p = (const uint8_t *)text.c_str(); *p;) {
    uint32_t c = *p++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c < 0x80) {
      out += (char)c;
      continue;
    }
    c &= 0x3F >> more;
    for (; more > 0 && (*p & 0xC0) == 0x80; more--) c = c << 6 | (*p++ & 0x3F);
    if (c >= 0x10000) {
      snprintf(hex, sizeof hex, "\\u%04x", (unsigned)(0xD7C0 + (c >> 10)));
      out += hex;
      c = 0xDC00 + (c & 0x3FF);
    }
    snprintf(hex, sizeof hex, "\\u%04x", (unsigned)c);
    out += hex;
  }
  return out;
}

}  // namespace

// ---- What the sketch calls -------------------------------------------------------------------

bool SandboxKitFiles::upload(const char *name, Source &from, size_t length, const char *type, JsonObjectConst meta) {
  if (!named(name)) return false;
  String headers = "Content-Type: ";
  headers += type ? type : typeOf(name);
  if (meta.size() > 0) headers += "\r\nX-File-Meta: " + ascii(SandboxKitDevice::text(meta));
  return ask("PUT ", String("/device/files/") + name, false, &from, length, headers);
}

bool SandboxKitFiles::get(const char *name, uint8_t *buffer, size_t size, size_t &length, long version) {
  _buffer = buffer;
  _size = size;
  _text = nullptr;
  const bool good = download(name, version);
  length = good ? _got : 0;
  return good;
}

bool SandboxKitFiles::get(const char *name, String &text, long version) {
  _buffer = nullptr;
  _text = &text;
  return download(name, version);
}

bool SandboxKitFiles::get(const char *name, Print &to, long version) {
  _buffer = nullptr;
  _text = nullptr;
  _print = &to;
  return download(name, version);
}

bool SandboxKitFiles::info(const char *name, SandboxKitFile &file) {
  if (!named(name) || !ask("GET ", String("/files/") + name + "?info=1")) return false;
  const String answer = std::move(_device._http->answer);
  read(SandboxKitJson{answer.c_str(), answer.length()}["file"], file);
  return true;
}

bool SandboxKitFiles::remove(const char *name) { return named(name) && ask("DELETE ", String("/files/") + name); }

/// Page by page, each small enough for the memory.
bool SandboxKitFiles::pages(const char *prefix, Caller &caller) {
  if (*prefix && !named(prefix)) return false;
  String cursor;
  do {
    String path = "/files?limit=5&prefix=";
    path += prefix;
    if (cursor.length()) {
      path += "&cursor=";
      char hex[4];
      for (unsigned int i = 0; i < cursor.length(); i++) {
        snprintf(hex, sizeof hex, "%%%02X", (unsigned)(uint8_t)cursor.charAt(i));
        path += hex;
      }
    }
    if (!ask("GET ", path)) return false;
    // Taken out of the transport: f may ask for something itself.
    const String answer = std::move(_device._http->answer);
    const SandboxKitJson j{answer.c_str(), answer.length()};
    const SandboxKitJson files = j["files"];
    SandboxKitJson item;
    while (files.next(item)) {
      SandboxKitFile file;
      read(item, file);
      if (!caller.tell(file)) return true;
    }
    cursor = j["next_cursor"].text();
  } while (cursor.length());
  return true;
}

void SandboxKitFiles::read(SandboxKitJson j, SandboxKitFile &file) {
  file.name = j["name"].text();
  file.type = j["type"].text();
  file.sha256 = j["sha256"].text();
  file.updated = j["updated"].text();
  file.size = (size_t)j["size"].number();
  file.version = (long)j["version"].number();
  file.meta = String();
  const SandboxKitJson meta = j["meta"];
  if (meta.isObject()) {
    file.meta.reserve(meta.length);
    for (size_t i = 0; i < meta.length; i++) file.meta += meta.at[i];
  }
}

// ---- Requests --------------------------------------------------------------------------------

bool SandboxKitFiles::wrong(int status, const char *code, const String &message) {
  _error = SandboxKitError{status, code, message};
  return false;
}

/// A name goes into the path as it is.
bool SandboxKitFiles::named(const char *name) {
  _retryAfter = -1;
  bool good = name && *name;
  for (const char *p = name; good && *p; p++) good = isalnum((unsigned char)*p) || strchr("._-/", *p);
  return good || wrong(0, "invalid_name", "a file name is letters, digits, \".\", \"_\" and \"-\" in parts joined by \"/\"");
}

bool SandboxKitFiles::download(const char *name, long version) {
  if (!named(name)) return false;
  String path = String("/files/") + name;
  if (version > 0) path += "?version=" + sandboxKitJson(version);
  return ask("GET ", path, true);
}

bool SandboxKitFiles::take(const uint8_t *data, size_t length) {
  if (_buffer) {
    _full = length > _size - _got;
    if (!_full) memcpy(_buffer + _got, data, length);
  } else if (_text) {
    const size_t want = _text->length() + length;
    _text->reserve(want);
    for (size_t i = 0; i < length; i++) *_text += (char)data[i];
    _full = _text->length() != want;  // no memory left
  } else {
    _full = _print->write(data, length) != length;
  }
  _got += length;
  return !_full;
}

/// Up to three times when no answer came or the server failed; with the same key it is done once.
bool SandboxKitFiles::ask(const char *method, const String &path, bool toSink, Source *from, size_t length, const String &headers) {
  if (!_device._http) return wrong(0, "no_client", "files need a device made with a network client");
  const String key = from ? _device.nextKey() : String();
  bool renewed = false;
  for (int i = 1;;) {
    if (!ready()) return false;
    _got = 0;
    _full = false;
    if (toSink && _text) *_text = String();
    if (once(method, path, toSink, from, length, headers, key)) return true;
    if (_error.status == 401 && !renewed) {
      renewed = true;  // the temporary token ended: once more with a new one
      _device._temporary = String();
      continue;
    }
    const bool printed = toSink && !_buffer && !_text && _got;
    if (i >= TRIES || _full || printed || (_error.status > 0 && _error.status < 500) || _retryAfter > 5) return false;
    delay(1000 * (_retryAfter > 0 ? _retryAfter : i));
    i++;
  }
}

/// Has the connection free and a token to ask with.
bool SandboxKitFiles::ready() {
  SandboxKitDevice &d = _device;
  const int64_t end = d.now() + READY_MS;
  for (;;) {
    if (!d.running()) return wrong(0, "stopped", "start the device first");
    const int64_t t = d.now();
    if (d._phase == SandboxKitDevice::WAITING) {
      d._http->cut();  // it carries no uploads, so nothing is in doubt
      d._phase = SandboxKitDevice::IDLE;
      d._nextAt = t;
    }
    if (d._phase == SandboxKitDevice::IDLE && d._http->_state != SandboxKitTransport::BUSY) {  // busy: a firmware download
      if (d._temporary.length() && t < d._temporaryEndsAt) return true;
      d._nextAt = t;  // a hello now, not when the next sync is due
    }
    if (t > end) return wrong(0, "network", "the device is not connected");
    // Also the answer on its way. The wait after a failure is kept to.
    d.loop();
    delay(1);
  }
}

bool SandboxKitFiles::once(const char *method, const String &path, bool toSink, Source *from, size_t length, const String &headers, const String &key) {
  SandboxKitHttp &http = *_device._http;
  _retryAfter = -1;
  http._sink = toSink ? this : nullptr;
  if (from ? !start(path, *from, length, headers, key) : !http.send(method, path, String(), _device._temporary, String())) {
    return _full ? wrong(0, "unreadable", "the file to send could not be read") : wrong(0, "network", "could not connect, or the connection was lost");
  }
  int64_t since = _device.now();
  size_t got = 0;
  SandboxKitTransport::State state;
  while ((state = http.poll()) == SandboxKitTransport::BUSY) {
    if (_got != got) {
      since = _device.now();
      got = _got;
    } else if (_device.now() - since > QUIET_MS) {
      http.cut();
      return wrong(0, "timeout", "no answer in time");
    }
    delay(1);
  }
  if (state != SandboxKitTransport::DONE) {
    return _full ? wrong(0, "no_room", "the contents do not fit in the place given") : wrong(0, "network", "the connection was lost");
  }
  if (toSink && http.status == 200) return true;
  const SandboxKitJson j{http.answer.c_str(), http.answer.length()};
  const bool good = http.status >= 200 && http.status < 300;
  if (good && j["ok"]) return true;
  // A success that is not JSON did not come from the API (a captive portal, a proxy).
  _retryAfter = http.retryAfter;
  const String code = j["error"].text();
  return wrong(good ? 0 : http.status, code.length() ? code.c_str() : "not_json", j["message"].text());
}

/// A PUT without a copy of the contents in the memory. It returns when everything is on its way.
bool SandboxKitFiles::start(const String &path, Source &from, size_t length, const String &headers, const String &key) {
  SandboxKitHttp &http = *_device._http;
  if (!from.rewind()) {
    _full = true;
    return false;
  }
  String &r = http._request;
  r = "PUT " + http._base + path + " HTTP/1.1\r\nHost: " + http._host;
  if (http._port != 80 && http._port != 443) r += ":" + String(http._port);
  r += "\r\nUser-Agent: sandbox-kit-arduino\r\n" + headers;
  r += "\r\nContent-Length: " + String((unsigned long)length);
  r += "\r\nAuthorization: Bearer " + _device._temporary;
  r += "\r\nIdempotency-Key: " + key + "\r\n\r\n";
  http._reused = http._keep && millis() - http._usedAt < http._keepMs && http._client.connected();
  if (!http._reused) http._client.stop();
  if (!http.transmit()) return false;
  http._reused = false;  // should this connection turn out to be closed, the head alone must not go again
  uint8_t buffer[PIECE];
  while (length > 0) {
    const size_t want = length < PIECE ? length : PIECE;
    const uint8_t *p = from.piece(buffer, want);
    if (!p) {
      _full = true;
      http.cut();
      return false;
    }
    for (size_t left = want; left > 0;) {
      const size_t n = http._client.write(p, left);
      if (n == 0) {
        if (http._client.available()) return true;  // refused before all of it was there: read why
        http.cut();
        return false;
      }
      p += n;
      left -= n;
    }
    length -= want;
  }
  return true;
}
