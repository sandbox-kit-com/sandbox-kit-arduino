"""Files (computed bytes) from a real ESP32 to a real server (SANDBOX_KIT_SERVER), and back. Needs tests/.env; see .env.example."""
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
def test_files_board(dut, scheme):
    workspace = call("POST", "/_console/workspaces", {"name": "files test"})["workspace"]["id"]
    api = f"/v1/w/{workspace}"
    dut.write("\nrestart\n")
    dut.expect_exact("STARTED", timeout=60)
    dut.expect_exact("READY", timeout=60)
    if scheme == "https":
        pem = call("GET", api + "/ca?format=pem", raw=True).decode()
        dut.write("ca " + pem.strip().replace("\n", "|") + "|\n")
        dut.expect_exact("CA ")
    dut.write(f"begin {scheme}://{SERVER.split('://', 1)[1]}{api}\n")
    dut.expect_exact("BEGIN 1")
    dut.expect("HELLO", timeout=40)
    for n in range(10):
        dut.write(f"photo {n}\n")
        m = dut.expect(r"(DONE photo \d+ same=1|FAILED|DONE)[^\r\n]*", timeout=60)
        assert m.group(1).endswith(b"same=1"), m.group(0)
    dut.write("file\n")
    assert dut.expect(r"(DONE file same=1|FAILED|DONE)[^\r\n]*", timeout=60).group(1) == b"DONE file same=1"
