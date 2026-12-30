#pragma once

#include "Device.h"

/// What is known about a file.
struct SandboxKitFile {
  String name;
  String type;     ///< The media type, for example "image/jpeg".
  String sha256;
  String meta;     ///< The JSON object given to put(), as text.
  String updated;  ///< "2026-12-18T09:10:00.000Z"
  size_t size = 0;
  long version = 0;  ///< 1, 2, 3 ... each put() of the same name makes a new one.
};

/// Files, with the temporary token the device has. Every call returns when it is answered: loop()
/// stands still meanwhile, a second or so for a photo, up to a minute when there is no connection.
/// When one returns false, error() says why.
class SandboxKitFiles : private SandboxKitSink {
public:
  /// Start the device first.
  explicit SandboxKitFiles(SandboxKitDevice &device) : _device(device) {}
  SandboxKitFiles(const SandboxKitFiles &) = delete;
  SandboxKitFiles &operator=(const SandboxKitFiles &) = delete;

  /// Puts a file. The same name again makes a new version. `type`: known from the end of the name
  /// for the usual ones. `meta`: short texts kept with it.
  bool put(const char *name, const uint8_t *data, size_t length, const char *type = nullptr, JsonObjectConst meta = JsonObjectConst()) {
    Memory from(data);
    return upload(name, from, length, type, meta);
  }
  bool put(const char *name, const String &text, const char *type = nullptr, JsonObjectConst meta = JsonObjectConst()) {
    return put(name, (const uint8_t *)text.c_str(), text.length(), type, meta);
  }
  /// From an open file (LittleFS, SD...), in pieces: it need not fit in the memory.
  template <typename F, typename = decltype(std::declval<F &>().seek(0), std::declval<F &>().size())>
  bool put(const char *name, F &file, const char *type = nullptr, JsonObjectConst meta = JsonObjectConst()) {
    Opened<F> from(file);
    return upload(name, from, (size_t)file.size(), type, meta);
  }

  /// The contents, into a buffer of `size` bytes. `length` becomes how many there were. False with
  /// the code "no_room" when they do not fit. `version`: an earlier one.
  bool get(const char *name, uint8_t *buffer, size_t size, size_t &length, long version = 0);
  /// The contents of a text file.
  bool get(const char *name, String &text, long version = 0);
  /// The contents, to an open file or anything else that prints, in pieces. It is not tried again
  /// after a connection lost halfway: then the first part has been written.
  bool get(const char *name, Print &to, long version = 0);

  bool info(const char *name, SandboxKitFile &file);
  /// Every file whose name starts with `prefix` ("" for all), in the order of the names:
  /// bool f(const SandboxKitFile &file); false ends it.
  template <typename F> bool list(const char *prefix, F f) {
    Each<F> each(f);
    return pages(prefix, each);
  }
  /// Deletes a file and its earlier versions.
  bool remove(const char *name);

  /// Why the last call returned false.
  const SandboxKitError &error() const { return _error; }

private:
  /// Where an upload comes from. It is read again from the start when it is sent again.
  struct Source {
    virtual ~Source() {}
    virtual bool rewind() = 0;
    /// The next piece, up to `most` bytes; `buffer` is there to put it in. Null: it cannot be read.
    virtual const uint8_t *piece(uint8_t *buffer, size_t most) = 0;
  };
  struct Memory : Source {
    explicit Memory(const uint8_t *data) : data(data), at(data) {}
    bool rewind() override { at = data; return true; }
    const uint8_t *piece(uint8_t *, size_t most) override { const uint8_t *p = at; at += most; return p; }
    const uint8_t *data, *at;
  };
  template <typename F> struct Opened : Source {
    explicit Opened(F &file) : file(file) {}
    bool rewind() override { return file.seek(0); }
    const uint8_t *piece(uint8_t *buffer, size_t most) override {
      for (size_t n = 0; n < most;) {
        const int got = (int)file.read(buffer + n, most - n);
        if (got <= 0) return nullptr;
        n += (size_t)got;
      }
      return buffer;
    }
    F &file;
  };
  struct Caller {
    virtual ~Caller() {}
    virtual bool tell(const SandboxKitFile &file) = 0;
  };
  template <typename F> struct Each : Caller {
    explicit Each(F &f) : f(f) {}
    bool tell(const SandboxKitFile &file) override { return f(file); }
    F &f;
  };

  bool take(const uint8_t *data, size_t length) override;
  bool upload(const char *name, Source &from, size_t length, const char *type, JsonObjectConst meta);
  bool pages(const char *prefix, Caller &caller);
  bool download(const char *name, long version);
  bool named(const char *name);
  bool ready();
  bool ask(const char *method, const String &path, bool toSink = false, Source *from = nullptr, size_t length = 0, const String &headers = String());
  bool once(const char *method, const String &path, bool toSink, Source *from, size_t length, const String &headers, const String &key);
  bool start(const String &path, Source &from, size_t length, const String &headers, const String &key);
  bool wrong(int status, const char *code, const String &message);
  static void read(SandboxKitJson j, SandboxKitFile &file);

  SandboxKitDevice &_device;
  SandboxKitError _error{0, String(), String()};
  long _retryAfter = -1;

  // Where a download goes: one of the three.
  uint8_t *_buffer = nullptr;
  String *_text = nullptr;
  Print *_print = nullptr;
  size_t _size = 0, _got = 0;
  bool _full = false;
};
