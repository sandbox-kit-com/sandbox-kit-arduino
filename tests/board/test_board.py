"""A real board against a real server (SANDBOX_KIT_SERVER). Needs tests/.env; see .env.example."""
import json
import os
import time
import urllib.request

import pytest

SERVER = os.environ.get("SANDBOX_KIT_SERVER", "").rstrip("/")
pytestmark = pytest.mark.skipif(not SERVER, reason="SANDBOX_KIT_SERVER is not set")


def call(method, path, body=None, token=None):
    headers = {"Content-Type": "application/json", "X-CSRF-Token": "test", "User-Agent": "sandbox-kit-arduino-tests"}
    if token:
        headers["Authorization"] = f"Bearer {token}"
    r = urllib.request.Request(SERVER + path, json.dumps(body).encode() if body is not None else None, headers, method=method)
    with urllib.request.urlopen(r, timeout=30) as f:
        return json.loads(f.read())


def until(what, check, seconds=20):
    end = time.time() + seconds
    while time.time() < end:
        if check():
            return
        time.sleep(0.3)
    raise AssertionError(f"not in {seconds} s: {what}")


@pytest.mark.parametrize("scheme", ["http", "https"])
def test_board(dut, scheme, request):
    esp32 = "esp32" in str(request.config.getoption("--profile"))
    if scheme == "https" and not esp32:
        pytest.skip("https:// is tried on ESP32")
    workspace = call("POST", "/_console/workspaces", {"name": "board test"})["workspace"]["id"]
    console, api = f"/_console/w/{workspace}", f"/v1/w/{workspace}"
    call("POST", console + "/channels", {"name": "room"})
    url = scheme + "://" + SERVER.split("://", 1)[1] + api

    def begin():
        dut.expect_exact("READY", timeout=60)
        if scheme == "https":
            with urllib.request.urlopen(SERVER + api + "/ca?format=pem", timeout=30) as f:
                pem = f.read().decode()
            dut.write("ca " + pem.strip().replace("\n", "|") + "|\n")
            dut.expect_exact("CA ")
        dut.write(f"begin {url}\n")
        dut.expect_exact("BEGIN 1")

    print("workspace", workspace)
    dut.write("\nfresh\n")
    begin()
    name = dut.expect(r"HELLO (\S+) none", timeout=30).group(1).decode()

    log = call("GET", console + "/log")
    keys = [r["request"]["headers"].get("Idempotency-Key", "") for r in next(iter(v for v in log.values() if isinstance(v, list))) if r["path"].endswith("/hello")]
    assert keys and all(len(k) > 20 for k in keys), "keys have a random part"

    # Several records while it is running, each with its own time.
    for n in range(5):
        dut.write(f"send {n}\n")
        time.sleep(0.2)
    until("records", lambda: len(call("GET", api + "/channels/room/records")["records"]) == 5)

    call("POST", f"{console}/devices/{name}/state", {"desired": {"led": "on"}})
    dut.expect_exact("LED on", timeout=80)
    until("reported", lambda: call("GET", f"{console}/devices/{name}")["state"]["reported"] == {"led": "on"})

    # Active now: a command arrives while it waits, and waiting does not hold up loop().
    time.sleep(3)
    dut.write("stats\n")
    dut.expect(r"STATS waiting=(\d+)")
    time.sleep(5)
    dut.write("stats\n")
    m = dut.expect(r"STATS waiting=(\d+) any=(\d+) heap=(\d+)")
    assert int(m.group(1)) < 50, "loop() goes on while it waits"
    started = time.time()
    command = call("POST", f"{console}/devices/{name}/commands", {"name": "beep", "args": {"ms": 100}})
    dut.expect_exact("BEEP 100", timeout=10)
    print(f"command after {time.time() - started:.2f} s; {m.group(0).decode()}")
    until("result", lambda: call("GET", f"{console}/devices/{name}/commands")["commands"][0]["status"] == "done")
    assert command["ok"]

    # Pairing, and the device token is there after a restart.
    call("POST", f"{console}/devices/{name}/authenticate", {})
    dut.expect_exact("TOKEN saved", timeout=80)
    dut.expect_exact(f"HELLO {name} token", timeout=30)
    dut.write("restart\n")
    begin()
    dut.expect_exact(f"HELLO {name} token", timeout=30)
