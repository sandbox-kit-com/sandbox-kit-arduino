"""Before anything is built: iot.json as a C++ string for the scenarios sketch, and the examples that ble_board tests as they are."""
from pathlib import Path

ASK = """static String ask(const char *what) {
  String line;
  while (line.length() == 0) {
    Serial.println(what);
    delay(500);
    if (Serial.available()) line = Serial.readStringUntil('\\n');
    line.trim();
  }
  return line;
}
"""


def pytest_configure(config):
    folder = Path(__file__).parent / "scenarios"
    text = (folder / "iot.json").read_text(encoding="utf-8")
    # Pieces: some compilers limit the length of one string literal.
    pieces = [text[i:i + 8000] for i in range(0, len(text), 8000)]
    out = "#pragma once\nstatic const char SCENARIOS[] =\n" + "\n".join(f'R"SK({p})SK"' for p in pieces) + ";\n"
    target = folder / "scenarios.h"
    if not target.exists() or target.read_text(encoding="utf-8") != out:
        target.write_text(out, encoding="utf-8")
    here, examples = Path(__file__).parent / "ble_board", Path(__file__).parent.parent / "examples"
    gateway = (examples / "BleGateway/BleGateway.ino").read_text(encoding="utf-8")
    # Wi-Fi comes from .env; the workspace and the sensor are told by the test.
    for old, new in (
        ('const char *WIFI_SSID = "your-ssid";\nconst char *WIFI_PASSWORD = "your-password";\nconst char *WORKSPACE = "http://iot.sandbox-kit.com/v1/w/<ID>";\n', ASK),
        ("device.begin(WORKSPACE)", 'device.begin(ask("WORKSPACE?"))'),
        ("  if (!device.begin(", '  SENSORS[0] = strdup(ask("SENSOR?").c_str());\n  if (!device.begin('),
    ):
        assert gateway.count(old) == 1, old
        gateway = gateway.replace(old, new)
    copies = {"ble_board.ino": gateway, "Bthome.h": (examples / "BleGateway/Bthome.h").read_text(encoding="utf-8"),
              "peer_sensor/peer_sensor.ino": (examples / "BleSensor/BleSensor.ino").read_text(encoding="utf-8")}
    for name, text in copies.items():
        if not (here / name).exists() or (here / name).read_text(encoding="utf-8") != text:
            (here / name).write_text(text, encoding="utf-8")
