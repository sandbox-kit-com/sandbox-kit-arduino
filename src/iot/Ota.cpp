#include "Ota.h"

// The note kept across the restart: "<state><deployment> <version>". The states:
//   t  written, on trial from the next start
//   k  kept, "done" not reported yet
//   f  went back, "failed" not reported yet
//   b  went back, reported: this deployment is not tried again

namespace {
constexpr int64_t QUIET_MS = 30000;         // nothing arrives: give up this download. A crowded Wi-Fi is quiet for seconds
constexpr int64_t REPORT_MS = 10000;        // how long a report may hold up the update
constexpr int64_t RETRY_MS = 60000;         // after a download that was cut: 1, 2, 4 ... 64 minutes
}  // namespace

SandboxKitOta::SandboxKitOta(SandboxKitDevice &device, const char *publicKey) : _device(device), _key(publicKey), _updater(sandboxKitPlatformUpdater()) {}
SandboxKitOta::SandboxKitOta(SandboxKitDevice &device, const char *publicKey, SandboxKitUpdater &updater) : _device(device), _key(publicKey), _updater(&updater) {}

bool SandboxKitOta::begin() {
  // The download goes over the library's own HTTP.
  if (!_updater || !_device._http || _device._addon) return false;
  _device._addon = this;
  _device.on(new News(*this));

  const SandboxKitUpdater::Boot boot = _updater->boot();
  const String note = _updater->note();
  const int space = note.indexOf(' ');
  const char state = space > 0 ? note.charAt(0) : 0;
  if (state) {
    _deployment = note.substring(1, space);
    _version = note.substring(space + 1);
  }
  _trial = hurry = boot == SandboxKitUpdater::TRIAL;
  if (_trial) {
    // It would be offered the same update again and again.
    if (state == 't' && _version != _device._firmwareVersion) {
      _updater->goBack("the new firmware says it is " + (_device._firmwareVersion.length() ? _device._firmwareVersion : String("nothing")) + ", not " + _version + " (setFirmwareVersion)");
      return false;
    }
  } else if (state == 'k' || (state == 't' && _version == _device._firmwareVersion)) {
    _device.firmwareStatus("done", _version.c_str());
    _told = ' ';
  } else if (state == 'f' || (state == 't' && boot == SandboxKitUpdater::WENT_BACK)) {
    const String why = _updater->why();
    _device.firmwareStatus("failed", _version.c_str(), why.length() ? why.c_str() : "the new firmware restarted before it reached the server");
    _refused = _deployment;
    _told = 'b';
  } else if (state == 'b') {
    _refused = _deployment;
  } else if (state) {
    _updater->setNote(String());  // written by cable since then
  }
  return _device._firmwareVersion.length() > 0;
}

void SandboxKitOta::write(char state) { _updater->setNote(state == ' ' ? String() : String(state) + _deployment + " " + _version); }

/// The server has firmware for this device, other than the one it runs. It says so at every sync.
void SandboxKitOta::offered(SandboxKitJson f) {
  if (_state != IDLE || _trial || _told) return;
  const String deployment = f["deployment"].text();
  if (deployment != _deployment) {
    _tries = 0;
    _notBefore = 0;
  }
  if (_device.now() < _notBefore || deployment == _refused || _device._firmwareVersion.length() == 0) return;
  const String version = f["version"].text();
  if (_onStart && !_onStart(version)) return;
  _deployment = deployment;
  _version = version;
  _sha256 = f["sha256"].text();
  _size = (size_t)f["size"].number();
  // The signature is of the SHA-256, so it is known before anything is downloaded.
  if (!_updater->genuine(f["signature"].text(), _sha256, _key)) {
    refuse("the signature is not of this workspace (check the public key)");
    return;
  }
  _device.firmwareStatus("downloading", _version.c_str());
  _state = ASKED;
  _since = _device.now();
}

/// It will not work the next time either.
void SandboxKitOta::refuse(const char *why) {
  _updater->abort();
  _refused = _deployment;
  _state = IDLE;
  _device.firmwareStatus("failed", _version.c_str(), why);
  _device.tell(SandboxKitDevice::ERROR, {}, "firmware", 0, _version + " was not installed: " + why);
}

void SandboxKitOta::later(const char *why) {
  _updater->abort();
  _state = IDLE;
  _notBefore = _device.now() + _device.jitter(RETRY_MS << (_tries < 6 ? _tries : 6));
  if (_tries < 255) _tries++;
  _device.tell(SandboxKitDevice::ERROR, {}, "firmware", _device._http->status, String("the download did not finish, and is tried again later: ") + why);
}

bool SandboxKitOta::loop() {
  if (_state == IDLE) return false;
  SandboxKitHttp &http = *_device._http;
  const int64_t t = _device.now();
  if (_state == LOADING) {
    const size_t before = _done;
    switch (http.poll()) {
      case SandboxKitTransport::DONE:
        loaded();
        break;
      case SandboxKitTransport::FAILED:
        if (_wrong) refuse(_wrong);
        else later("the connection was lost");
        break;
      default:
        if (_done != before) {
          _since = t;
        } else if (t - _since > QUIET_MS) {
          http.cut();
          later("nothing arrives any more");
        }
    }
    return true;
  }
  // The report goes up first, if it can.
  if (_device._hasBatch || (_device.hasUploads() && t - _since < REPORT_MS)) return false;
  if (_state == ASKED) {
    load();
    return true;
  }
  if (_onRestart) _onRestart();
  _device.stop();
  _updater->restart();
  return true;
}

void SandboxKitOta::load() {
  _done = 0;
  _wrong = _updater->begin(_size);
  if (_wrong) {
    refuse(_wrong);
    return;
  }
  _since = _device.now();
  _state = LOADING;
  if (!_device._http->get("/device/firmware?download=1", _device._temporary, *this)) later("could not connect");
}

bool SandboxKitOta::take(const uint8_t *data, size_t length) {
  _done += length;
  _wrong = _done > _size ? "it is longer than announced" : _updater->write(data, length);
  if (_wrong) return false;
  if (_onProgress) _onProgress(_done, _size);
  return true;
}

void SandboxKitOta::loaded() {
  const int status = _device._http->status;
  if (status != 200) {
    if (status == 401) _device._temporary = String();  // it ended: hello, then again
    later("the server refused it");
    return;
  }
  _wrong = _done == _size ? _updater->end(_sha256) : "it is shorter than announced";
  if (!_wrong) {
    // First the note: without it, the new firmware would not know what to report.
    write('t');
    _wrong = _updater->activate();
    if (_wrong) _updater->setNote(String());
  }
  if (_wrong) {
    refuse(_wrong);
    return;
  }
  _device.firmwareStatus("installing", _version.c_str());
  _state = INSTALLED;
  _since = _device.now();
}

void SandboxKitOta::answered(bool sync) {
  if (_told && sync && !_device.hasUploads()) {
    write(_told);
    _told = 0;
  }
  if (!_trial) return;
  if (!sync) {
    // Do not wait for the next one: the sync is what the next update comes with.
    if (_device._temporary.length()) _device._nextAt = _device.now();
    return;
  }
  _trial = hurry = false;
  _updater->keep();
  if (_updater->note().startsWith("t")) {
    write('k');
    _device.firmwareStatus("done", _version.c_str());
    _told = ' ';
  }
}

void SandboxKitOta::stop() {
  if (_state != LOADING) return;
  _device._http->cut();
  _updater->abort();
  _state = IDLE;
}
