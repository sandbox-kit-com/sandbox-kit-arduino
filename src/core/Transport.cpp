#include "Transport.h"

bool SandboxKitHttp::setUrl(const String &url) {
  const bool tls = url.startsWith("https://");
  if (!tls && !url.startsWith("http://")) return false;
  const int start = tls ? 8 : 7;
  int slash = url.indexOf('/', start);
  if (slash < 0) slash = url.length();
  String host = url.substring(start, slash);
  _port = tls ? 443 : 80;
  const int colon = host.indexOf(':');
  if (colon >= 0) {
    _port = (uint16_t)host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
  }
  _base = url.substring(slash);
  while (_base.endsWith("/")) _base.remove(_base.length() - 1);
  _host = host;
  return _host.length() > 0 && _port != 0;
}

bool SandboxKitHttp::post(const String &path, const String &body, const String &token, const String &key) {
  _sink = nullptr;
  return send("POST ", path, body, token, key);
}

bool SandboxKitHttp::get(const String &path, const String &token, SandboxKitSink &sink) {
  _sink = &sink;
  return send("GET ", path, String(), token, String());
}

bool SandboxKitHttp::send(const char *method, const String &path, const String &body, const String &token, const String &key) {
  _request = String();
  _request.reserve(body.length() + token.length() + 260);
  _request += method;
  _request += _base;
  _request += path;
  _request += " HTTP/1.1\r\nHost: ";
  _request += _host;
  if (_port != 80 && _port != 443) {
    _request += ':';
    _request += String(_port);
  }
  _request += "\r\nUser-Agent: sandbox-kit-arduino\r\nContent-Type: application/json\r\nContent-Length: ";
  _request += String((unsigned long)body.length());
  if (token.length()) {
    _request += "\r\nAuthorization: Bearer ";
    _request += token;
  }
  if (key.length()) {
    _request += "\r\nIdempotency-Key: ";
    _request += key;
  }
  _request += "\r\n\r\n";
  _request += body;
  // The server closes a connection nobody uses. The board does not always notice, and would wait
  // for an answer that never comes; so an old one is not used again.
  _reused = _keep && millis() - _usedAt < _keepMs && _client.connected();
  if (!_reused) _client.stop();
  return transmit();
}

bool SandboxKitHttp::transmit() {
  _state = FAILED;
  _part = STATUS;
  _line = String();
  answer = String();
  status = 0;
  retryAfter = -1;
  _left = -1;
  _chunked = false;
  _keep = true;
  _keepMs = 4000;
  while (_reused && _client.available()) _client.read();  // nothing of an earlier answer
  if (!_reused && !_client.connect(_host.c_str(), _port)) return false;
  const uint8_t *data = (const uint8_t *)_request.c_str();
  size_t left = _request.length();
  while (left > 0) {
    const size_t n = _client.write(data, left);
    if (n == 0) {
      if (_reused) {
        _reused = false;
        _client.stop();
        return transmit();
      }
      _client.stop();
      return false;
    }
    data += n;
    left -= n;
  }
  _client.flush();
  _state = BUSY;
  return true;
}

/// Adds what has arrived to the current line; true when it is complete.
bool SandboxKitHttp::line() {
  while (_client.available()) {
    const int c = _client.read();
    if (c < 0) return false;
    if (c == '\n') return true;
    if (c != '\r' && _line.length() < 512) _line += (char)c;
  }
  return false;
}

SandboxKitTransport::State SandboxKitHttp::poll() {
  if (_state != BUSY) return _state;
  size_t given = 0;  // to the sink, in this call
  for (;;) {
    if (_part == BODY || _part == CHUNK) {
      uint8_t buffer[257];
      while (_left != 0 && _client.available()) {
        size_t want = sizeof(buffer) - 1;
        if (_left > 0 && (size_t)_left < want) want = (size_t)_left;
        const int n = _client.read(buffer, want);
        if (n <= 0) break;
        if (_sink && status == 200) {
          if (_left > 0) _left -= n;
          if (!_sink->take(buffer, (size_t)n)) return fail();
          given += (size_t)n;
          if (given >= 4096 && _left != 0) return BUSY;  // the sketch has its turn
          continue;
        }
        if (answer.length() + (size_t)n > maxAnswer) return fail();
        buffer[n] = 0;  // JSON has no zero byte in it
        answer += (const char *)buffer;
        if (_left > 0) _left -= n;
      }
      if (_left == 0) {
        if (_part == BODY) return finish();
        _part = CHUNK_END;
        _line = String();
        continue;
      }
      if (!_client.connected() && !_client.available()) return _left < 0 && _part == BODY ? finish() : fail();
      return BUSY;
    }
    if (!line()) {
      if (_client.connected() || _client.available()) return BUSY;
      // The server closed a connection kept from the request before, without reading this one.
      if (_reused && _part == STATUS && _line.length() == 0) {
        _reused = false;
        _client.stop();
        return transmit() ? BUSY : FAILED;
      }
      return fail();
    }
    const String text = _line;
    _line = String();
    switch (_part) {
      case STATUS: {
        const int space = text.indexOf(' ');
        if (!text.startsWith("HTTP/") || space < 0) return fail();
        status = (int)text.substring(space + 1).toInt();
        if (text.startsWith("HTTP/1.0")) _keep = false;
        _part = HEADERS;
        break;
      }
      case HEADERS: {
        if (text.length() > 0) {
          const int colon = text.indexOf(':');
          if (colon <= 0) break;
          String name = text.substring(0, colon), value = text.substring(colon + 1);
          name.toLowerCase();
          value.trim();
          if (name == "content-length") {
            _left = value.toInt();
          } else if (name == "retry-after") {
            retryAfter = value.toInt();
          } else if (name == "keep-alive") {
            // "timeout=5, max=100": a second less, for the way there.
            const int at = value.indexOf("timeout=");
            const long seconds = at >= 0 ? value.substring(at + 8).toInt() : 0;
            if (seconds > 0 && seconds < 3600) _keepMs = (uint32_t)(seconds - 1) * 1000;
          } else {
            value.toLowerCase();
            if (name == "transfer-encoding" && value.indexOf("chunked") >= 0) _chunked = true;
            if (name == "connection" && value.indexOf("close") >= 0) _keep = false;
          }
          break;
        }
        if (status >= 100 && status < 200) {  // 100 Continue: the answer follows
          _part = STATUS;
          break;
        }
        _part = _chunked ? CHUNK_SIZE : BODY;
        if (_part == BODY && _left < 0) _keep = false;
        break;
      }
      case CHUNK_SIZE:
        _left = strtol(text.c_str(), nullptr, 16);
        _part = _left > 0 ? CHUNK : TRAILER;
        break;
      case CHUNK_END:
        _part = CHUNK_SIZE;
        break;
      case TRAILER:
        if (text.length() == 0) return finish();
        break;
      default:
        break;
    }
  }
}

SandboxKitTransport::State SandboxKitHttp::finish() {
  if (!_keep) _client.stop();
  _usedAt = millis();
  _request = String();
  return _state = DONE;
}

SandboxKitTransport::State SandboxKitHttp::fail() {
  cut();
  return _state = FAILED;
}

void SandboxKitHttp::cut() {
  _client.stop();
  _keep = false;
  _request = String();
  _state = IDLE;
}
