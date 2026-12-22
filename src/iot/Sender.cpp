#include "Sender.h"

bool SandboxKitSender::sendJson(const char *channel, const String &record) {
  if (loop()) return false;
  _status = 0;
  _since = millis();
  return _busy = _http.post(String("/channels/") + channel, record, _key, String());
}

bool SandboxKitSender::loop() {
  if (!_busy) return false;
  const SandboxKitTransport::State state = _http.poll();
  if (state == SandboxKitTransport::BUSY) {
    if (millis() - _since < 15000) return true;
    _http.cut();
  } else if (state == SandboxKitTransport::DONE) {
    _status = _http.status;
  }
  return _busy = false;
}
