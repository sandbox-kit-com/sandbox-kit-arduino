# SandboxKit (Arduino)

[日本語](README.ja.md)

Client library for [Sandbox Kit](https://sandbox-kit.com/): a place to try and learn cloud services, free and with no sign-up.

Now in it: **`SandboxKitIoT.h`**, a device of [IoT Sandbox Kit](https://iot.sandbox-kit.com/): send values and see them on a chart, turn an LED on from the screen, and give the board commands. The JavaScript library, which the virtual devices on the management screen run on, follows the same rules.

> Version 0.x: names may still change. Sandbox Kit promises nothing about storage or availability; do not use it for work.
>
> Send only what anybody may see. No real names, addresses or contact details, and no photos you took (they may carry the place they were taken): use made-up data. See [what to put in, and what not](https://sandbox-kit.com/guide/#data).

Boards: ESP32 family (Arduino core 3.x), and CH32V with Ethernet (see below). Needs [ArduinoJson](https://arduinojson.org/) 7.

## Try it

1. Create a workspace at [iot.sandbox-kit.com](https://iot.sandbox-kit.com/), and a channel `room`.
2. Open the example **Lamp**, fill in your Wi-Fi and the workspace's ID, and upload.
3. The board appears under Devices. Set `{"led": "on"}` in its State tab.

```cpp
#include <WiFi.h>
#include <SandboxKitIoT.h>

WiFiClient client;
SandboxKitDevice device(client);

void setup() {
  // connect to Wi-Fi first
  device.onDesired([](JsonObjectConst state) {      // the state asked for on the screen
    const bool on = state["led"] == "on";
    digitalWrite(LED_BUILTIN, on);
    device.report("led", on ? "on" : "off");        // tell what it became
  });
  device.begin("http://iot.sandbox-kit.com/v1/w/<ID>");
}

void loop() {
  device.loop();
  static uint32_t last = 0;
  if (millis() - last >= 10000) {
    last = millis();
    device.send("room", "temperature", 25.3);
  }
}
```

## What it does for you

| It takes care of | Why |
|---|---|
| Saying hello, and again when the temporary token ends | Temporary tokens are short-lived on purpose; no record is lost over it |
| The pace of syncing | The server decides it (`next_sync`), and can slow every device down when busy |
| Waiting while someone operates the device, **without holding up `loop()`** | Instructions arrive at once, and buttons and sensors go on. `HTTPClient` would stop `loop()` for up to 25 seconds |
| Sending again after a lost answer | The same key goes with it: records are not doubled, and a command neither gets lost nor runs twice |
| Measured times | Records carry the time of `send()` in the server's clock, also when they were kept offline. No NTP needed |
| Keeping the device token across restarts | Saved first, then used; that tells the server it was kept |

Connecting still blocks, because the network client does: a moment for `http://`, 3 to 5 seconds (measured on an ESP32) for the TLS handshake of `https://`. The connection is kept for the next request when the server allows it.

## Small boards: only what you use costs memory

What a sketch does not call is left out by the linker. On a CH32V203RB (128 KB flash, 64 KB RAM), where the Ethernet and TCP of the core alone take 42 KB of flash:

| The sketch uses | Flash | Added |
|---|---|---|
| `SandboxKitSender`: sends values, nothing else | 47 KB | 6 KB |
| `SandboxKitDevice` with `send()` | 59 KB | 17 KB |
| ... and `onDesired()`, `report()` (ArduinoJson comes in here) | 66 KB | 25 KB |

Limits of memory, set for the whole build (`build_opt.h`, `build_flags`): `SANDBOX_KIT_MAX_ANSWER` (the longest answer; 16384, or 4096 on small boards) and `SANDBOX_KIT_BATCH_BYTES` (records in one request; 6000 or 1500).

**Remote updates (OTA)**: the example **Ota** (ESP32) or **OtaEthernet** (CH32V) replaces itself with the firmware you deploy on the management screen.

```cpp
#include <SandboxKitOta.h>                       // only in a sketch that uses it

SandboxKitOta ota(device, "<the public key on the Deployments screen>");

// in setup()
device.setFirmwareVersion("1.0.0");              // raise it every time
ota.begin();                                     // before device.begin()
```

The signature is checked, then the firmware is written beside the running one and started on trial. Once it has synced with the server it is kept, and `done` is reported. When it crashes or does not sync in 3 minutes, the one before comes back and reports `failed` and why. Leave the Wi-Fi password out of the firmware you deploy (an ESP32 remembers the Wi-Fi it joined). More in the [guide](https://iot.sandbox-kit.com/docs/ota.html).

On CH32V, turn on Tools > **Remote Update** (`update=on`), for the first upload and for every file you deploy. A sketch can then be about a third of the flash. While new firmware is on trial, the watchdog runs, to restart the board when it crashes, and one hardware timer is taken; both go on after the firmware is kept, until the next restart. Use version 1.1 or later of the core: it refuses a file that was cut short, and also goes back from firmware that stops before `setup()`. A board written with 1.0 has to be written by cable once more, because an update over the network does not replace the loader that does this.

**A key instead of a token (ESP32)**: a device token is enough for most. With a key the board shows nothing secret at all: it signs its hello, and the private key, made on the board at the first start, never leaves it.

```cpp
#include <SandboxKitKey.h>                       // only in a sketch that uses it

SandboxKitKey key(device);
// in setup(), before device.begin():
if (!key.begin()) Serial.println(key.error());
```

The first hello tells the server the public key. Attach authentication on the screen (or give a provisioning token), and from then on only this key opens the device. The key is kept in Preferences, which are readable by someone with the board in their hands unless you turn on NVS encryption. Signing takes about 0.2 seconds, at hello only.

**A certificate of the key (ESP32)**: with `SandboxKitCertificate` the device shows a certificate of the same key: what an authority says about the key, good for a limited time. Once authenticated, it asks the authority of the workspace for one (good for a year), and gets the next after two thirds of the time. When the certificate has ended or is revoked, the device says hello with its key as before and gets another; to shut a device out, revoke its key too.

```cpp
#include <SandboxKitCertificate.h>               // only in a sketch that uses it

SandboxKitKey key(device);
SandboxKitCertificate certificate(key);
// in setup(), before device.begin():
if (!key.begin()) Serial.println(key.error());
certificate.begin();
```

**Gateways**: a device can carry what others say that cannot reach the server themselves, such as BLE or LoRa sensors.

```cpp
#include <SandboxKitGateway.h>                   // only in a sketch that uses it

SandboxKitGateway gateway(device);

void heard(const String &address, float celsius) {   // call it from your radio code, in the task of loop()
  gateway.child(address, "ble-thermo").send("cold", "temperature", celsius);
}
```

Each child is a device of its own on the server. `child()` always gives the same one for the same ID, with the `send()`, `report()`, `event()`, `log()`, `onDesired()` and `onCommand()` of a `SandboxKitDevice`. Values carry the time they were heard. Call `heard()` when a child is there with nothing to send. A child not heard for a minute is left out, so one that stopped goes offline on the server too. First set the communication of the gateway's profile to "gateway" on the management screen. On an ESP32 each child takes about 0.5 KB of memory.

The example **BleGateway** hears thermometers that broadcast in the [BTHome](https://bthome.io/) format, and sends only those whose address you wrote down. Without a thermometer, upload the example **BleSensor** to a second ESP32 (its values are made up). A sketch with both Wi-Fi and BLE is large: choose the "Huge APP" partition scheme.

**Files (ESP32)**: put and read what is larger than a value, such as a finely measured waveform or a picture for a screen (up to 256 KB each). The example **Waveform** sends five seconds of vibration (computed) on a command. Put in only what anybody may see. The example **Camera** sends a picture drawn by the program instead of a photo: photos you took may carry information about you, so do not send them.

```cpp
#include <SandboxKitFiles.h>                     // only in a sketch that uses it

SandboxKitFiles files(device);                   // with the device's temporary token: no API key

files.put("pump1/latest.csv", data, length);     // the same name again makes a new version
File f = LittleFS.open("/log.csv");
files.put("pump1/log.csv", f);                    // read and sent 1 KB at a time: it need not fit in memory
files.get("signage/menu.jpg", buffer, sizeof buffer, length);
if (!files.get("note.txt", text)) Serial.println(files.error().message);
```

Each call returns when it is finished (usually about a second for 30 KB; without a connection it gives up after about a minute with `false`), and `loop()` stands still meanwhile. When an answer is lost it is sent again, without a second version. More in the [guide](https://iot.sandbox-kit.com/docs/files.html).

**Testing a board**: the example **DeviceTest** writes a sketch to an ESP32 and checks with pytest what it did ([guide](https://iot.sandbox-kit.com/docs/test.html)).

**CH32V** ([ArduinoCore-CH32RV](https://github.com/ch32-riscv-ug/ArduinoCore-CH32RV) 1.1): tried on CH32V203RB, V307 and V407 over `http://`; see the example **LampEthernet**. One thing differs from ESP32: ArduinoJson needs `-DARDUINOJSON_ENABLE_STD_STREAM=0` in `build_opt.h` (the example has it).

**What differs from board to board** — the hardware ID, the model, random numbers and where the device token is kept — is in the library (`src/platform/`), not in your sketch. ESP32 keeps the token in Preferences, CH32V at the end of its flash. A sketch without a device reserves nothing. On other boards, give your own place with `setTokenStore()`.

## http:// or https://

- `WiFiClient` with `http://`: light. Fine for values that are no secret; anyone on the way can read them, and the tokens too.
- `WiFiClientSecure` with `https://`: use it with device tokens and data you want to protect. `client.setCACert(...)` (the certificate is on the management screen) also checks that it is the real server; `client.setInsecure()` encrypts without checking.

## Methods

| | |
|---|---|
| `begin(url)`, `loop()`, `stop()` | |
| `send(channel, field, value)`, `send(channel, doc)` | One field, or a JsonDocument with several (add `time` when measured earlier) |
| `report(key, value)`, `report(object)` | The state it is in now |
| `event(type, data, level)`, `log(message, level)`, `info(key, value)` | |
| `onDesired`, `onConfig`, `onFirmware` | What comes down |
| `onCommand(name, handler)` | The handler fills in the result and returns whether it worked |
| `onHello`, `onDeviceToken`, `onError`, `onDropped` | What happened |
| `flush(timeoutMs)` | Until everything has gone up: before deep sleep |
| `setHardwareId`, `setHardware`, `setFirmwareVersion` | Known on ESP32 and CH32V unless set |
| `setDeviceToken`, `setProvisioningToken`, `setTokenStore` | Authentication |
| `SandboxKitOta`: `begin()`, `onStart(f)`, `onProgress(f)`, `onRestart(f)`, `busy()`, `onTrial()` | Remote updates. `onStart` returning `false` means not now; a device that sleeps waits until `busy()` is `false`. `SANDBOX_KIT_TRIAL_MS` (180000) is the time on trial |
| `SandboxKitFiles`: `put(name, data, length)`, `put(name, text)`, `put(name, file)`, `get(name, buffer, size, length)`, `get(name, text)`, `get(name, print)`, `info(name, file)`, `list(prefix, f)`, `remove(name)`, `error()` | Files. `put` also takes a type and metadata. `list` hands them to `f(const SandboxKitFile &)` one by one; `false` ends it |
| `SandboxKitGateway`: `child(id, hardware)`, `count()`, `setMaxRecords()`; `heard()` of a child | Carries others that cannot reach the server themselves |
| `SandboxKitKey`: `begin()`, `error()`, `publicKey()`, `fingerprint()` | Signs hello with a key made on the board |
| `SandboxKitCertificate`: `begin()`, `fingerprint()`, `expires()` | Shows a certificate of the key, gets it and renews it |
| `SandboxKitSender`: `begin(url)`, `send(channel, field, value)`, `loop()`, `status()`, `setKey(key)` | Only sends records; one at a time |
| `setWait`, `setBatchMs`, `setMaxRecords` | Waiting (on), uploads in one request (1000 ms), records kept offline (100) |

## Tests

`cd tests && uv run pytest` runs on the PC ([host-arduino-core](https://github.com/tanakamasayuki/host-arduino-core), [pytest-embedded-arduino-cli](https://github.com/tanakamasayuki/pytest-embedded-arduino-cli)). `tests/board` runs on an ESP32 (copy `tests/.env.example` to `.env`, then `uv run --env-file .env pytest board --profile esp32`). `tests/scenarios/iot.json` says step by step what a device must do; every client library of Sandbox Kit plays the same file. It is copied from the server's repository, so propose changes in an issue.

MIT License
