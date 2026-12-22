# Changelog

## Unreleased
- (EN) IoT: `SandboxKitDevice` for ESP32 — hello, sync, waiting without blocking `loop()`, sending again without doubling, the device token in Preferences
- (EN) IoT: `SandboxKitSender`, which only sends; CH32V boards with Ethernet; what a sketch does not use costs no memory
- (EN) Example `DeviceTest`: test a real board with pytest, from the upload to what it did
- (JA) IoT: ESP32 向けの `SandboxKitDevice`（名乗り、同期、`loop()` を止めない待ち受け、二重にならない送り直し、デバイストークンの保存）
- (JA) IoT: 送るだけの `SandboxKitSender`、イーサネットのある CH32V、使わない機能がメモリを使わない作り
- (JA) 見本 `DeviceTest`: 書き込みから動きの確認まで、実機を pytest でテストする
