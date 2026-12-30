"""A gateway with 30 children on a real ESP32, against a real server (SANDBOX_KIT_SERVER)."""
import json
import os
import time
import urllib.request

import pytest

SERVER = os.environ.get("SANDBOX_KIT_SERVER", "").rstrip("/")
pytestmark = pytest.mark.skipif(not SERVER, reason="SANDBOX_KIT_SERVER is not set")


def call(method, path, body=None):
    headers = {"Content-Type": "application/json", "X-CSRF-Token": "test", "User-Agent": "sandbox-kit-arduino-tests"}
    r = urllib.request.Request(SERVER + path, json.dumps(body).encode() if body is not None else None, headers, method=method)
    with urllib.request.urlopen(r, timeout=30) as f:
        return json.loads(f.read())


def test_gateway_board(dut):
    workspace = call("POST", "/_console/workspaces", {"name": "gateway test"})["workspace"]["id"]
    api, console = f"/v1/w/{workspace}", f"/_console/w/{workspace}"
    call("POST", console + "/channels", {"name": "room"})
    dut.expect_exact("READY", timeout=60)
    dut.write(f"begin http://{SERVER.split('://', 1)[1]}{api}\n")
    name = dut.expect(r"HELLO (\S+)", timeout=60).group(1).decode()
    call("POST", console + "/profiles", {"name": "Gateway"})
    call("POST", console + "/profiles/Gateway/provisioning", {"communication": "gateway"})
    call("POST", f"{console}/devices/{name}", {"profile": "Gateway"})
    dut.write("go\n")
    print("MEASURED", dut.expect(r"CHILDREN 30 bytes each=\d+", timeout=20).group(0), flush=True)
    until = time.time() + 60
    while time.time() < until:
        records = call("GET", api + "/channels/room/records?limit=100")["records"]
        if len(records) == 30:
            break
        time.sleep(1)
    assert sorted(r["values"]["temperature"] for r in records) == [20 + i / 10 for i in range(30)]
    children = [d for d in call("GET", console + "/devices")["devices"] if d["gateway"] == name]
    assert len(children) == 30
    child = next(d["name"] for d in children if d["hardware_id"] == "c8:1f:07")
    started = time.time()
    call("POST", f"{console}/devices/{child}/commands", {"name": "beep", "args": {"ms": 100}})
    dut.expect_exact("BEEP 100", timeout=70)
    print("MEASURED", "command after %.1f s" % (time.time() - started), flush=True)
    until = time.time() + 20
    while time.time() < until and call("GET", f"{console}/devices/{child}/commands")["commands"][0]["status"] != "done":
        time.sleep(0.5)
    assert call("GET", f"{console}/devices/{child}/commands")["commands"][0]["result"] == {"beeped": 100}
