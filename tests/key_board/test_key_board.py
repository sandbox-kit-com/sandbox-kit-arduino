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


def join(dut, scheme):
    """A new workspace, and start(word, begin): restarts the board, and gives the fingerprint of its key."""
    workspace = call("POST", "/_console/workspaces", {"name": "key test"})["workspace"]["id"]
    api, console = f"/v1/w/{workspace}", f"/_console/w/{workspace}"

    def start(word, begin="begin"):
        dut.write(f"\n{word}\n")
        dut.expect_exact("STARTED", timeout=60)
        dut.expect_exact("READY", timeout=60)
        if scheme == "https":
            pem = call("GET", api + "/ca?format=pem", raw=True).decode()
            dut.write("ca " + pem.strip().replace("\n", "|") + "|\n")
            dut.expect_exact("CA ")
        dut.write(f"{begin} {scheme}://{SERVER.split('://', 1)[1]}{api}\n")
        m = dut.expect(r"KEY 1 ([0-9a-f]{64}) in \d+ ms", timeout=20)
        measured(m.group(0), dut.expect(r"SIGN [^\r\n]+").group(0))
        dut.expect_exact("BEGIN 1")
        return m.group(1)

    return console, start


def measured(*a):
    print("MEASURED", *a, flush=True)


@pytest.mark.parametrize("scheme", ["http", "https"])
def test_key_board(dut, scheme):
    console, start = join(dut, scheme)
    made = start("forget")
    name = dut.expect(r"HELLO (\S+) none", timeout=60).group(1).decode()
    call("POST", f"{console}/devices/{name}/authenticate")
    dut.expect_exact(f"HELLO {name} key", timeout=90)
    assert start("restart") == made, "the same key after a restart"
    dut.expect_exact(f"HELLO {name} key", timeout=60)
    # Another key with the same hardware ID is not taken for this device.
    assert start("forget") != made
    dut.expect(r"ERROR 401 ", timeout=60)


@pytest.mark.parametrize("scheme", ["http", "https"])
def test_certificate_board(dut, scheme):
    """Asked for once, kept, and shown after a restart, even when the key itself is no longer taken."""
    console, start = join(dut, scheme)
    listed = lambda kind: [c for c in call("GET", f"{console}/certificates")["certificates"] if c["kind"] == kind and not c["revoked"]]
    revoke = lambda c: call("POST", f"{console}/certificates/{c['fingerprint']}/revoke", {})
    start("forget", "certificate")
    name = dut.expect(r"HELLO (\S+) none", timeout=60).group(1).decode()
    assert not listed("certificate")
    call("POST", f"{console}/devices/{name}/authenticate")
    dut.expect_exact(f"HELLO {name} key", timeout=90)
    m = dut.expect(r"CERTIFICATE \[([0-9a-f]{64})\][^\r\n]*", timeout=30)
    measured(m.group(0))
    mine = m.group(1).decode()
    assert [c["fingerprint"] for c in listed("certificate")] == [mine]
    revoke(listed("key")[0])
    start("restart", "certificate")
    dut.expect_exact(f"CERTIFICATE [{mine}]", timeout=30)
    dut.expect_exact(f"HELLO {name} key", timeout=60)
    assert len(listed("certificate")) == 1
    # The certificate too: refused.
    revoke(listed("certificate")[0])
    start("restart", "certificate")
    dut.expect_exact("ERROR 401 bad_signature the certificate or key is revoked", timeout=60)
