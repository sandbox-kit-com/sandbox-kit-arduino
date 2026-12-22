#include "Json.h"

namespace {

const char *space(const char *p, const char *end) {
  while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
  return p;
}

/// The end of the value that starts at p; `end` when it is cut off.
const char *skip(const char *p, const char *end) {
  int depth = 0;
  bool text = false;
  for (; p < end; p++) {
    const char c = *p;
    if (text) {
      if (c == '\\') p++;
      else if (c == '"') { text = false; if (depth == 0) return p + 1; }
    } else if (c == '"') {
      text = true;
    } else if (c == '{' || c == '[') {
      depth++;
    } else if (c == '}' || c == ']') {
      if (depth == 0) return p;
      if (--depth == 0) return p + 1;
    } else if (depth == 0 && (c == ',' || c == ' ' || c == '\n' || c == '\r' || c == '\t')) {
      return p;
    }
  }
  return end;
}

}  // namespace

SandboxKitJson SandboxKitJson::operator[](const char *key) const {
  SandboxKitJson none;
  if (!isObject()) return none;
  const size_t n = strlen(key);
  const char *end = at + length, *p = space(at + 1, end);
  while (p < end && *p == '"') {
    const char *name = p + 1;
    p = skip(p, end);
    const bool same = (size_t)(p - name) == n + 1 && memcmp(name, key, n) == 0;
    p = space(p, end);
    if (p >= end || *p != ':') return none;
    p = space(p + 1, end);
    const char *value = p;
    p = skip(p, end);
    if (same) {
      SandboxKitJson found;
      found.at = value;
      found.length = (size_t)(p - value);
      return found.length == 0 || found.is("null") ? none : found;
    }
    p = space(p, end);
    if (p < end && *p == ',') p = space(p + 1, end);
  }
  return none;
}

bool SandboxKitJson::next(SandboxKitJson &item) const {
  if (!at || *at != '[') return false;
  const char *end = at + length, *p = space(item.at ? item.at + item.length : at + 1, end);
  if (item.at && p < end && *p == ',') p = space(p + 1, end);
  if (p >= end || *p == ']') return false;
  item.at = p;
  item.length = (size_t)(skip(p, end) - p);
  return item.length > 0;
}

String SandboxKitJson::text() const {
  String out;
  if (!at) return out;
  const bool quoted = *at == '"';
  const char *end = at + length - (quoted ? 1 : 0);
  for (const char *p = at + (quoted ? 1 : 0); p < end; p++) {
    char c = *p;
    if (quoted && c == '\\' && p + 1 < end) {
      c = *++p;
      if (c == 'n') c = '\n';
      else if (c == 't') c = '\t';
      else if (c == 'u') { c = '?'; p += 4; }  // the server writes UTF-8, not \u
    }
    out += c;
  }
  return out;
}

int64_t SandboxKitJson::number(int64_t otherwise) const {
  if (!at) return otherwise;
  const char *p = at, *end = at + length;
  if (p < end && *p == '"') p++;
  const bool minus = p < end && *p == '-';
  if (minus) p++;
  if (p >= end || *p < '0' || *p > '9') return otherwise;
  int64_t n = 0;
  for (; p < end && *p >= '0' && *p <= '9'; p++) n = n * 10 + (*p - '0');
  return minus ? -n : n;
}

String sandboxKitJson(const char *text) {
  String out = "\"";
  for (const char *p = text ? text : ""; *p; p++) {
    const char c = *p;
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if ((uint8_t)c < 0x20) {
      static const char hex[] = "0123456789abcdef";
      out += "\\u00";
      out += (char)('0' + (c >> 4));
      out += hex[c & 15];
    } else {
      out += c;
    }
  }
  out += '"';
  return out;
}

String sandboxKitJson(int64_t number) {
  char buffer[24];
  char *p = buffer + sizeof(buffer);
  *--p = 0;
  uint64_t n = number < 0 ? (uint64_t)0 - (uint64_t)number : (uint64_t)number;
  do {
    *--p = (char)('0' + n % 10);
    n /= 10;
  } while (n);
  if (number < 0) *--p = '-';
  return String(p);
}

/// Up to 4 decimals: sensors have no more to say. Not a number: null.
String sandboxKitJson(double number) {
  if (!(number > -9.0e14 && number < 9.0e14)) return "null";
  const bool minus = number < 0;
  if (minus) number = -number;
  const int64_t scaled = (int64_t)(number * 10000.0 + 0.5);
  String out = sandboxKitJson(minus && scaled ? -(scaled / 10000) : scaled / 10000);
  if (minus && scaled && scaled < 10000) out = "-0";
  int32_t rest = (int32_t)(scaled % 10000);
  if (rest) {
    out += '.';
    for (int32_t unit = 1000; rest; unit /= 10) {
      out += (char)('0' + rest / unit);
      rest %= unit;
    }
  }
  return out;
}
