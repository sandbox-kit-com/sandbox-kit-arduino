# SandboxKit（Arduino）

[English](README.md)

[Sandbox Kit](https://sandbox-kit.com/)（クラウドのサービスを、無料・登録なしで試して学ぶ場所）のクライアントライブラリです。

今入っているのは **`SandboxKitIoT.h`**、[IoT Sandbox Kit](https://iot.sandbox-kit.com/) のデバイスです。値を送ってグラフで見る、画面から LED を点ける、ボードにコマンドを送る、ができます。管理画面の仮想デバイスを動かしている JavaScript のライブラリも、同じ決まりで動きます。

> 0.x のあいだは、名前が変わることがあります。Sandbox Kit は、保存も稼働も約束しません。仕事には使わないでください。
>
> 送るのは、人に見られても大丈夫なデータだけにします。本物の名前・住所・連絡先や、自分で撮った写真（撮った場所が入っていることがあります）は使わず、作り物で試します。くわしくは[入れてよいもの、だめなもの](https://sandbox-kit.com/guide/#data)にあります。

対応するボードは、ESP32 系（Arduino コア 3.x）と、イーサネットのある CH32V（下の説明を見てください）です。[ArduinoJson](https://arduinojson.org/) 7 を使います。

## 試す

1. [iot.sandbox-kit.com](https://iot.sandbox-kit.com/) でワークスペースを作り、チャネル `room` を作成する。
2. サンプルの **Lamp** を開き、Wi-Fi とワークスペースの ID を入れて書き込む。
3. 「デバイス」にボードが出る。「ステート」のタブで `{"led": "on"}` を送信する。

```cpp
#include <WiFi.h>
#include <SandboxKitIoT.h>

WiFiClient client;
SandboxKitDevice device(client);

void setup() {
  // 先に Wi-Fi につなぐ
  device.onDesired([](JsonObjectConst state) {      // 画面で決めた、あるべき状態
    const bool on = state["led"] == "on";
    digitalWrite(LED_BUILTIN, on);
    device.report("led", on ? "on" : "off");        // そうなったことを知らせる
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

## ライブラリが受け持つこと

| 受け持つこと | 理由 |
|---|---|
| 名乗り（hello）と、一時トークンが切れたときの名乗り直し | 一時トークンは、わざと短くしてある。そのせいでレコードを失わない |
| 同期の間隔 | サーバーが決める（`next_sync`）。混んでいるときは、全台をゆっくりにできる |
| 誰かが操作しているあいだの待ち受け。**`loop()` は止めない** | 指示がすぐ届き、ボタンもセンサーも動き続ける。`HTTPClient` では、最大25秒 `loop()` が止まる |
| 応答が届かなかったときの送り直し | 同じキーを付けて送る。レコードは二重にならず、コマンドは失われず、2回実行もしない |
| 計測時刻 | `send()` した時刻を、サーバーの時計に直して付ける。つながらないあいだにためたものも同じ。NTP は要らない |
| 再起動しても残る、デバイストークンの保存 | 先に保存し、それから使う。使ったことで、サーバーは保存できたとわかる |

つなぐあいだだけは止まります（ネットワークのクライアントがそう作られているため）。`http://` なら一瞬、`https://` は TLS の握手で3〜5秒です（ESP32 で測った値）。サーバーが許すあいだは、つないだままにして次の通信に使います。

## 小さなボード: 使った分だけメモリを使う

スケッチが呼ばない機能は、リンカが落とします。CH32V203RB（フラッシュ 128KB、RAM 64KB）で測った値です。コアのイーサネットと TCP だけで、フラッシュを 42KB 使います。

| スケッチが使うもの | フラッシュ | 増える分 |
|---|---|---|
| `SandboxKitSender`: 値を送るだけ | 47KB | 6KB |
| `SandboxKitDevice` と `send()` | 59KB | 17KB |
| さらに `onDesired()` と `report()`（ここで ArduinoJson が入る） | 66KB | 25KB |

メモリの上限は、ビルド全体に効く形（`build_opt.h`、`build_flags`）で決めます。`SANDBOX_KIT_MAX_ANSWER`（応答の最大の長さ。16384、小さなボードでは 4096）と、`SANDBOX_KIT_BATCH_BYTES`（1回に送るレコードの量。6000 か 1500）です。

**遠くからの更新（OTA）**: サンプル **Ota**（ESP32）と **OtaEthernet**（CH32V）は、管理画面から配ったファームウェアに、自分を入れ替えます。

```cpp
#include <SandboxKitOta.h>                       // 使うスケッチだけが読み込む

SandboxKitOta ota(device, "<「配布」の画面の公開鍵>");

// setup() の中
device.setFirmwareVersion("1.0.0");              // 毎回上げる
ota.begin();                                     // device.begin() より先に
```

署名を確かめてから受け取り、今のものの隣に書いて、仮に起動します。サーバーと同期できたら本採用にして `done` を、落ちたり3分以内に同期できなかったりしたら、前のものに戻して `failed` と理由を報告します。配るファイルに、Wi-Fi のパスワードを入れないでください（ESP32 は、一度つないだ Wi-Fi を覚えています）。くわしくは[ガイド](https://iot.sandbox-kit.com/docs/ota.html)にあります。

CH32V では、「ツール」の **Remote Update** を On（`update=on`）にして、最初の書き込みも、配るファイルも作ります。On にすると、入れられるスケッチの大きさは、フラッシュの3分の1ほどになります。仮の起動のあいだは、落ちたときに再起動するためにウォッチドッグを動かし、ハードウェアタイマーを1つ使います。どちらも、本採用のあと、次に再起動するまで続きます。コアは 1.1 以上を使ってください。途中で切れたファイルを断り、`setup()` より前で止まった版からも戻ります。1.0 で書いたボードは、一度ケーブルで書き直してください（戻す役のローダーは、遠くからの更新では入れ替わりません）。

**トークンの代わりに鍵（ESP32）**: ふだんはデバイストークンで足ります。鍵を使うと、秘密を一度も送りません。ボードが名乗りに署名し、最初の起動でボードが作った秘密鍵は、ボードの外に出ません。

```cpp
#include <SandboxKitKey.h>                       // 使うスケッチだけが読み込む

SandboxKitKey key(device);
// setup() の中、device.begin() の前:
if (!key.begin()) Serial.println(key.error());
```

最初の名乗りで、公開鍵をサーバーに知らせます。管理画面で認証を付ける（またはプロビジョニングトークンを渡す）と、そのあとは、この鍵を持つものだけがそのデバイスとして名乗れます。鍵は Preferences に置くので、NVS の暗号化を使わなければ、ボードを手にした人には読めます。署名にかかるのは約0.2秒で、名乗るときだけです。

**鍵の証明書（ESP32）**: `SandboxKitCertificate` を使うと、同じ鍵の証明書で名乗ります。証明書は、鍵がだれのものかを認証局が保証したもので、期限があります。デバイスは、認証できたあとに、ワークスペースの認証局へ頼んで証明書をもらい（1年有効）、期限の3分の2が過ぎたら次をもらいます。期限が切れたり失効したりしたら、登録済みの鍵で名乗って、もらい直します。デバイスを締め出すときは、鍵も失効させます。

```cpp
#include <SandboxKitCertificate.h>               // 使うスケッチだけが読み込む

SandboxKitKey key(device);
SandboxKitCertificate certificate(key);
// setup() の中、device.begin() の前:
if (!key.begin()) Serial.println(key.error());
certificate.begin();
```

**ゲートウェイ**: BLE や LoRa のセンサーのように、自分ではサーバーにつながらないものの代わりに送り、受け取ります。

```cpp
#include <SandboxKitGateway.h>                   // 使うスケッチだけが読み込む

SandboxKitGateway gateway(device);

void heard(const String &address, float celsius) {   // 無線を受けるあなたのコードから、loop() と同じタスクで呼ぶ
  gateway.child(address, "ble-thermo").send("cold", "temperature", celsius);
}
```

子は、サーバーでは1台ずつのデバイスになります。`child()` は、同じ ID ならいつも同じものを返し、`SandboxKitDevice` と同じ `send()`・`report()`・`event()`・`log()`・`onDesired()`・`onCommand()` を持ちます。値には、聞こえた時刻が付きます。値がなくても聞こえたときは、`heard()` を呼びます。1分聞こえない子は、送る中身に入れません。だから、止まった子はサーバーでもオフラインになります。先に、管理画面でゲートウェイのプロファイルの通信の型を「ゲートウェイ」にします。ESP32 では、子1台で約0.5 KB のメモリを使います。

サンプル **BleGateway** は、[BTHome](https://bthome.io/) で放送する温度計を聞き取って送ります。聞こえたもののうち、書いておいたアドレスのものだけを送ります。温度計がなければ、サンプル **BleSensor** をもう1台の ESP32 に書き込みます（値は作り物です）。Wi-Fi と BLE の両方を使うスケッチは大きいので、Partition Scheme は「Huge APP」にします。

**ファイル（ESP32）**: 細かく測った波形や、画面に出す画像のような、値より大きなもの（1つ 256KB まで）を置く、読む。サンプル **Waveform** は、コマンドで5秒分の振動の波形（計算で作ったもの）を送ります。人に見られても大丈夫なものだけを置いてください。サンプル **Camera** は、カメラの代わりにプログラムで描いた絵を送ります。撮った写真は、本人の情報が入ることがあるので送らないでください。

```cpp
#include <SandboxKitFiles.h>                     // 使うスケッチだけが読み込む

SandboxKitFiles files(device);                   // デバイスの一時トークンで送る。API キーは要らない

files.put("pump1/latest.csv", data, length);     // 同じ名前なら、新しい版になる
File f = LittleFS.open("/log.csv");
files.put("pump1/log.csv", f);                    // 1KB ずつ読んで送る。全部がメモリに入らなくてよい
files.get("signage/menu.jpg", buffer, sizeof buffer, length);
if (!files.get("note.txt", text)) Serial.println(files.error().message);
```

どれも、終わるまで戻りません（30KB で、ふつうは1秒ほど。つながっていないときは、1分ほどであきらめて `false`）。そのあいだ `loop()` は止まります。応答が届かなかったときは送り直し、版は二重になりません。くわしくは[ガイド](https://iot.sandbox-kit.com/docs/files.html)にあります。

**実機のテスト**: サンプル **DeviceTest** は、ESP32 にスケッチを書き込み、その動きを pytest で確かめます（[ガイド](https://iot.sandbox-kit.com/docs/test.html)）。

**CH32V**（[ArduinoCore-CH32RV](https://github.com/ch32-riscv-ug/ArduinoCore-CH32RV) 1.1）: CH32V203RB・V307・V407 で、`http://` を使って動かしました。サンプルは **LampEthernet** です。ESP32 と違うのは、ArduinoJson のために `build_opt.h` に `-DARDUINOJSON_ENABLE_STD_STREAM=0` が要ることだけです（サンプルに入っています）。

**ボードごとに違うこと**（端末の ID、機種の名前、乱数、デバイストークンの保存先）は、スケッチではなくライブラリ（`src/platform/`）が受け持ちます。トークンは、ESP32 では Preferences、CH32V ではフラッシュの終わりに残します。デバイスを使わないスケッチは、場所を取りません。ほかのボードでは、`setTokenStore()` で保存先を渡してください。

## http:// と https://

- `WiFiClient` と `http://`: 軽い。秘密でない値ならこれで十分。途中の誰でも、値もトークンも読める。
- `WiFiClientSecure` と `https://`: デバイストークンや、守りたいデータを送るときに使う。`client.setCACert(...)`（証明書は管理画面にある）なら、本物のサーバーかも確かめる。`client.setInsecure()` は、暗号にするだけで確かめない。

## メソッド

| | |
|---|---|
| `begin(url)`、`loop()`、`stop()` | 始める、続ける、止める |
| `send(channel, field, value)`、`send(channel, doc)` | 1つの値、または JsonDocument でいくつかまとめて（前に測ったものなら `time` を付ける） |
| `report(key, value)`、`report(object)` | 今の状態を知らせる |
| `event(type, data, level)`、`log(message, level)`、`info(key, value)` | イベント、デバイスログ、情報と診断 |
| `onDesired`、`onConfig`、`onFirmware` | 届いたもの |
| `onCommand(name, handler)` | 結果を入れて、うまくいったかを返す |
| `onHello`、`onDeviceToken`、`onError`、`onDropped` | 起きたこと |
| `flush(timeoutMs)` | 全部送り終わるまで待つ。ディープスリープの前に使う |
| `setHardwareId`、`setHardware`、`setFirmwareVersion` | ESP32 と CH32V では、決めなくてもわかる |
| `setDeviceToken`、`setProvisioningToken`、`setTokenStore` | 認証 |
| `SandboxKitOta`: `begin()`、`onStart(f)`、`onProgress(f)`、`onRestart(f)`、`busy()`、`onTrial()` | 遠くからの更新。`onStart` で `false` を返すと、今は入れない。眠るデバイスは、`busy()` が `false` になってから眠る。`SANDBOX_KIT_TRIAL_MS`（180000）は、仮の起動の時間 |
| `SandboxKitFiles`: `put(name, data, length)`、`put(name, text)`、`put(name, file)`、`get(name, buffer, size, length)`、`get(name, text)`、`get(name, print)`、`info(name, file)`、`list(prefix, f)`、`remove(name)`、`error()` | ファイル。`put` には、種類とメタデータも付けられる。`list` は1つずつ `f(const SandboxKitFile &)` に渡し、`false` を返すと終わる |
| `SandboxKitGateway`: `child(id, hardware)`、`count()`、`setMaxRecords()`。子の `heard()` | 自分ではつながらないものの代わりに送り、受け取る |
| `SandboxKitKey`: `begin()`、`error()`、`publicKey()`、`fingerprint()` | ボードが作った鍵で、名乗りに署名する |
| `SandboxKitCertificate`: `begin()`、`fingerprint()`、`expires()` | 鍵の証明書をもらい、それで名乗り、期限の前に取り直す |
| `SandboxKitSender`: `begin(url)`、`send(channel, field, value)`、`loop()`、`status()`、`setKey(key)` | レコードを1つずつ送るだけ |
| `setWait`、`setBatchMs`、`setMaxRecords` | 待ち受け（オン）、1回にまとめる間隔（1000ミリ秒）、つながらないあいだにためる数（100） |

## テスト

`cd tests && uv run pytest` で、PC の上で動きます（[host-arduino-core](https://github.com/tanakamasayuki/host-arduino-core)、[pytest-embedded-arduino-cli](https://github.com/tanakamasayuki/pytest-embedded-arduino-cli)）。`tests/board` は ESP32 の実機で動かします（`tests/.env.example` を `.env` に写して値を入れ、`uv run --env-file .env pytest board --profile esp32`）。`tests/scenarios/iot.json` に、デバイスがすることを順に書いてあります。Sandbox Kit のどのクライアントライブラリも、同じファイルで確かめます。原本はサーバーのリポジトリにあるので、変えたいときは issue で知らせてください。

MIT License
