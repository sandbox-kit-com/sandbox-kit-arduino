"""A key of a real ESP32 against a real server (SANDBOX_KIT_SERVER): told, attached on the screen, and used after a restart."""
import json
import os
import urllib.request

import pytest

SERVER = os.environ.get("SANDBOX_KIT_SERVER", "").rstrip("/")
pytestmark = pytest.mark.skipif(not SERVER, reason="SANDBOX_KIT_SERVER is not set")


def call(method, path, body=None, raw=False):
    headers = {"Content-Type": "application/json", "X-CSRF-Token": "test", "User-Agent": "sandbox-kit-arduino-tests"}
    r = urllib.request.Request(SERVER + path, json.dumps(body).encode() if body is not None else None, headers, method=method)
    with urllib.request.urlopen(r, timeout=30) as f:
        return f.read() if raw else json.loads(f.read())


@pytest.mark.parametrize("scheme", ["http", "https"])
def test_key_board(dut, scheme):
    workspace = call("POST", "/_console/workspaces", {"name": "key test"})["workspace"]["id"]
    api, console = f"/v1/w/{workspace}", f"/_console/w/{workspace}"

    def start(word):
        dut.write(f"\n{word}\n")
        dut.expect_exact("STARTED", timeout=60)
        dut.expect_exact("READY", timeout=60)
        if scheme == "https":
            pem = call("GET", api + "/ca?format=pem", raw=True).decode()
            dut.write("ca " + pem.strip().replace("\n", "|") + "|\n")
            dut.expect_exact("CA ")
        dut.write(f"begin {scheme}://{SERVER.split('://', 1)[1]}{api}\n")
        m = dut.expect(r"KEY 1 ([0-9a-f]{64}) in \d+ ms", timeout=20)
        print(m.group(0), dut.expect(r"SIGN [^\r\n]+").group(0))
        dut.expect_exact("BEGIN 1")
        return m.group(1)

    print = lambda *a: __import__("builtins").print("MEASURED", *a, flush=True)  # noqa: A001
    made = start("forget")
    name = dut.expect(r"HELLO (\S+) none", timeout=60).group(1).decode()
    call("POST", f"{console}/devices/{name}/authenticate")
    dut.expect_exact(f"HELLO {name} key", timeout=90)
    assert start("restart") == made, "the same key after a restart"
    dut.expect_exact(f"HELLO {name} key", timeout=60)
    # Another key with the same hardware ID is not taken for this device.
    assert start("forget") != made
    dut.expect(r"ERROR 401 ", timeout=60)
