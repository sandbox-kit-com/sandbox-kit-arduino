# Changelog

## Unreleased
- (EN) IoT: `SandboxKitDevice` for ESP32 — hello, sync, waiting without blocking `loop()`, sending again without doubling, the device token in Preferences
- (EN) IoT: `SandboxKitSender`, which only sends; CH32V boards with Ethernet; what a sketch does not use costs no memory
- (EN) Example `DeviceTest`: test a real board with pytest, from the upload to what it did
- (EN) IoT: `SandboxKitOta` replaces the firmware of an ESP32 over the network, checks it first, and goes back when it does not work; example `Ota`
- (EN) IoT: `SandboxKitFiles` puts, reads, lists and deletes files (photos, pictures for a screen) with the temporary token of the device; example `Camera`
- (JA) IoT: ファイル（写真、画面に出す画像）を置く、読む、並べる、消す `SandboxKitFiles`。デバイスの一時トークンを使い、API キーは要らない。見本 `Camera`
- (JA) IoT: ESP32 のファームウェアを遠くから入れ替える `SandboxKitOta`（入れる前の確かめ、動かないときの巻き戻し）、見本 `Ota`
- (JA) IoT: ESP32 向けの `SandboxKitDevice`（名乗り、同期、`loop()` を止めない待ち受け、二重にならない送り直し、デバイストークンの保存）
- (JA) IoT: 送るだけの `SandboxKitSender`、イーサネットのある CH32V、使わない機能がメモリを使わない作り
- (JA) 見本 `DeviceTest`: 書き込みから動きの確認まで、実機を pytest でテストする
