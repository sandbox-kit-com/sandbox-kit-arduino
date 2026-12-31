"""The examples BleGateway and BleSensor on two real ESP32 boards, against a real server (SANDBOX_KIT_SERVER):
  pytest ble_board --profile esp32
The second board is TEST_SERIAL_PORT_PEER_SENSOR in .env (or --peer-port sensor:<port>)."""
import json
import os
import time
import urllib.request

import pytest

SERVER = os.environ.get("SANDBOX_KIT_SERVER", "").rstrip("/")
pytestmark = pytest.mark.skipif(not SERVER, reason="SANDBOX_KIT_SERVER is not set")
SECONDS = 120


def call(method, path, body=None):
    headers = {"Content-Type": "application/json", "X-CSRF-Token": "test", "User-Agent": "sandbox-kit-arduino-tests"}
    r = urllib.request.Request(SERVER + path, json.dumps(body).encode() if body is not None else None, headers, method=method)
    with urllib.request.urlopen(r, timeout=30) as f:
        return json.loads(f.read())


def test_ble_board(dut, peers):
    workspace = call("POST", "/_console/workspaces", {"name": "BLE test"})["workspace"]["id"]
    api, console = f"/v1/w/{workspace}", f"/_console/w/{workspace}"
    call("POST", console + "/channels", {"name": "room"})
    address = peers["sensor"].expect(r"([0-9a-f:]{17}) says no\. \d+", timeout=60).group(1).decode()
    dut.expect_exact("SENSOR?", timeout=60)
    dut.write(address.upper() + "\n")  # as somebody may have written it down
    dut.expect_exact("WORKSPACE?", timeout=20)
    dut.write(f"http://{SERVER.split('://', 1)[1]}{api}\n")
    name = dut.expect(r"I am (\S+)", timeout=60).group(1).decode()
    call("POST", console + "/profiles", {"name": "Gateway"})
    call("POST", console + "/profiles/Gateway/provisioning", {"communication": "gateway"})
    call("POST", f"{console}/devices/{name}", {"profile": "Gateway"})
    dut.expect(address + r": \d", timeout=30)
    time.sleep(SECONDS)
    records = call("GET", api + "/channels/room/records?limit=100")["records"]
    values = [r["values"] for r in records]
    print("MEASURED", len(values), "records in", SECONDS, "s (one is said every 10 s)", flush=True)
    assert len(values) >= SECONDS / 10 * 0.75
    for v in values:
        assert v["battery"] == 97 and 22 <= v["temperature"] <= 26.9 and 45 <= v["humidity"] <= 54.5
        # Both are made from the number of the message: halves of two messages do not get mixed.
        n = round((v["temperature"] - 22) * 10)
        assert abs(v["humidity"] - (45 + n % 10 * 0.5)) < 0.01 or abs(v["humidity"] - (50 + n % 10 * 0.5)) < 0.01, v
    assert len({v["temperature"] for v in values}) == len(values), "each message is sent once"
    children = [d for d in call("GET", console + "/devices")["devices"] if d["gateway"] == name]
    assert [c["hardware_id"] for c in children] == [address], "only the one that was named"
