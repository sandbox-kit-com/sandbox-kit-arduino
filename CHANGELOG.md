# Changelog

## Unreleased
- (EN) IoT: `SandboxKitDevice` for ESP32 — hello, sync, waiting without blocking `loop()`, sending again without doubling, the device token in Preferences
- (EN) IoT: `SandboxKitSender`, which only sends; CH32V boards with Ethernet; what a sketch does not use costs no memory
- (EN) Example `DeviceTest`: test a real board with pytest, from the upload to what it did
- (EN) IoT: `SandboxKitOta` replaces the firmware of an ESP32 over the network, checks it first, and goes back when it does not work; example `Ota`
- (EN) IoT: `SandboxKitFiles` puts, reads, lists and deletes files (waveforms, pictures for a screen) with the temporary token of the device; examples `Waveform`, `Camera` (sends a drawn picture)
- (EN) IoT: `SandboxKitGateway` carries others that cannot reach the server themselves (BLE, LoRa)
- (JA) IoT: 自分ではつながらないもの（BLE、LoRa）の代わりに送り、受け取る `SandboxKitGateway`
- (EN) IoT: `SandboxKitOta` also on CH32V boards with Ethernet, with the Remote Update of ArduinoCore-CH32RV 1.1; example `OtaEthernet`
- (JA) IoT: `SandboxKitOta` が、イーサネットのある CH32V でも動く（ArduinoCore-CH32RV 1.1 の Remote Update を使う）、見本 `OtaEthernet`
- (EN) IoT: `SandboxKitKey` signs hello on an ESP32 with a key made on the board, instead of showing a device token
- (JA) IoT: ESP32 で、デバイストークンの代わりに、ボードが作った鍵で名乗りに署名する `SandboxKitKey`
- (EN) IoT: `SandboxKitCertificate` shows a certificate of that key, gets it and renews it
- (JA) IoT: その鍵の証明書をもらい、それで名乗り、期限の前に取り直す `SandboxKitCertificate`
- (EN) IoT: examples `BleGateway` and `BleSensor`: real BLE thermometers (BTHome) through a gateway
- (JA) IoT: BLE の温度計（BTHome）をゲートウェイで運ぶ見本 `BleGateway` と `BleSensor`
- (JA) IoT: ファイル（波形、画面に出す画像）を置く、読む、並べる、消す `SandboxKitFiles`。デバイスの一時トークンを使い、API キーは要らない。見本 `Waveform`、`Camera`（描いた絵を送る）
- (JA) IoT: ESP32 のファームウェアを遠くから入れ替える `SandboxKitOta`（入れる前の確かめ、動かないときの巻き戻し）、見本 `Ota`
- (JA) IoT: ESP32 向けの `SandboxKitDevice`（名乗り、同期、`loop()` を止めない待ち受け、二重にならない送り直し、デバイストークンの保存）
- (JA) IoT: 送るだけの `SandboxKitSender`、イーサネットのある CH32V、使わない機能がメモリを使わない作り
- (JA) 見本 `DeviceTest`: 書き込みから動きの確認まで、実機を pytest でテストする
