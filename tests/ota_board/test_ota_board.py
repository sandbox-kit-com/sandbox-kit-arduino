"""Firmware replaced over the network on a real board (ESP32, CH32V), and every way back. Needs tests/.env."""
import json
import os
import shutil
import subprocess
import time
import urllib.request
from pathlib import Path

import pexpect
import pytest

SERVER = os.environ.get("SANDBOX_KIT_SERVER", "").rstrip("/")
HERE = Path(__file__).parent
pytestmark = pytest.mark.skipif(not SERVER, reason="SANDBOX_KIT_SERVER is not set")


def call(method, path, body=None, data=None):
    headers = {"Content-Type": "application/octet-stream" if data else "application/json", "X-CSRF-Token": "test", "User-Agent": "sandbox-kit-arduino-tests"}
    r = urllib.request.Request(SERVER + path, data or (json.dumps(body).encode() if body is not None else None), headers, method=method)
    with urllib.request.urlopen(r, timeout=60) as f:
        return json.loads(f.read())


def build(folder, profile, **defines):
    """The .bin of a variant. It has no Wi-Fi settings in it: it goes to a server."""
    sketch = folder / "ota_board"  # the same for all: only the sketch is compiled again
    sketch.mkdir(exist_ok=True)
    for name in ("ota_board.ino", "build_opt.h"):
        shutil.copy(HERE / name, sketch)
    (sketch / "sketch.yaml").write_text((HERE / "sketch.yaml").read_text().replace("../../", str(HERE.parent.parent)))
    (sketch / "variant.h").write_text("".join(f"#define {k} {v}\n" for k, v in defines.items()))
    if profile != "esp32":
        for name in ("includes.cache", "libraries.cache"):  # with them this library was left out of the link, the second time
            (folder / "build" / name).unlink(missing_ok=True)
    r = subprocess.run(["arduino-cli", "compile", "--profile", profile, "--build-path", str(folder / "build"), str(sketch)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-2000:]
    return (folder / "build" / "ota_board.ino.bin").read_bytes()


@pytest.fixture(scope="module")
def bins(request):
    """Built before the board is taken: others wait for it."""
    profile = request.config.getoption("--profile")
    profile = profile[0] if isinstance(profile, (list, tuple)) else profile or "esp32"
    tmp_path = HERE / "build" / ("variants-" + profile)  # stays: the next run compiles only what changed
    tmp_path.mkdir(parents=True, exist_ok=True)
    return {
        "1.1.0": build(tmp_path, profile, VERSION='"1.1.0"'),
        "1.2.0": build(tmp_path, profile, VERSION='"1.2.0"', BROKEN_HANG="1"),
        "1.3.0": build(tmp_path, profile, VERSION='"1.3.0"', BROKEN_CRASH="1"),
        "1.4.0": build(tmp_path, profile, VERSION='"1.4.0"', SAYS='"1.0.0"'),
        "1.3.1": build(tmp_path, profile, VERSION='"1.3.1"', BROKEN_EARLY="1"),
        "1.5.0": build(tmp_path, profile, VERSION='"1.5.0"'),
    }


def test_ota_board(bins, dut, request):
    esp32 = "esp32" in str(request.config.getoption("--profile"))
    workspace = call("POST", "/_console/workspaces", {"name": "ota test"})["workspace"]["id"]
    console, api = f"/_console/w/{workspace}", f"/v1/w/{workspace}"
    key = call("GET", console + "/firmware")["public_key"]
    host = SERVER.split("://", 1)[1]
    print("size", len(bins["1.1.0"]), "workspace", workspace)

    def set(name, value):
        dut.write(f"{name} {value}\n")
        dut.expect_exact(f"SET {name}", timeout=10)

    def deploy(version, data=None):
        f = call("POST", f"{console}/firmware?name=lamp&version={version}&hardware={hardware}", data=data or bins[version])["firmware"]["id"]
        call("POST", console + "/deployments", {"firmware": f, "target_kind": "all"})
        dut.write("poke\n")

    def status(want, version, seconds=60):
        end = time.time() + seconds
        while time.time() < end:
            s = call("GET", f"{console}/devices/{name}")
            if s["firmware"] and (s["firmware"]["status"], s["firmware"]["version"]) == (want, version):
                return s["firmware"]["message"], s["device"]["firmware_version"]
            time.sleep(1)
        raise AssertionError(f"not {want} {version}: {s['firmware']}")

    # What it said while it started may be from before the port was opened: ask.
    end = time.time() + 90
    while True:
        dut.write("?\n")
        try:
            dut.expect_exact("READY", timeout=3)
            break
        except pexpect.TIMEOUT:
            assert time.time() < end, "the board does not answer"
    time.sleep(1)
    set("url", f"http://{host}{api}")
    set("key", key)
    if esp32:
        with urllib.request.urlopen(SERVER + api + "/ca?format=pem", timeout=30) as f:
            set("ca", f.read().decode().strip().replace("\n", "|") + "|")
    dut.write("restart\n")
    dut.expect_exact("BOOT 1.0.0", timeout=30)
    name = dut.expect(r"HELLO (\S+) trial=0", timeout=60).group(1).decode()
    hardware = call("GET", f"{console}/devices/{name}")["device"]["hardware"]
    print("hardware", hardware)

    # http://, and the power is lost in the middle: still 1.0.0, and it starts again.
    started = time.time()
    deploy("1.1.0")
    dut.expect_exact("PROGRESS 50", timeout=240)
    dut.write("restart\n")
    dut.expect_exact("BOOT 1.0.0", timeout=30)
    dut.expect_exact("PROGRESS 10 ", timeout=240)
    loading = time.time()
    print(dut.expect(r"RESTARTING [^\r\n]*\r?\n", timeout=420).group(0).decode(), f"in {time.time() - loading:.1f} s")
    dut.expect_exact("BOOT 1.1.0", timeout=30)
    dut.expect_exact(f"HELLO {name} trial=1", timeout=60)
    assert status("done", "1.1.0") == ("", "1.1.0")
    print(f"1.1.0 after {time.time() - started:.0f} s")
    # Kept: a restart does not go back.
    if esp32:
        set("url", f"https://{host}{api}")
    dut.write("restart\n")
    dut.expect_exact("BOOT 1.1.0", timeout=30)
    dut.expect_exact(f"HELLO {name} trial=0", timeout=60)

    # Over https:// from here, where the board can. It hangs in setup(): back after the time of the trial.
    deploy("1.2.0")
    dut.expect_exact("BOOT 1.2.0", timeout=420)
    hung = time.time()
    dut.expect_exact("BOOT 1.1.0", timeout=100)
    print(f"back after {time.time() - hung:.0f} s")
    message, runs = status("failed", "1.2.0", 60)
    assert "did not reach the server in time" in message and runs == "1.1.0", message

    # It crashes at once. A CH32V does not restart by itself then: the watchdog does it.
    deploy("1.3.0")
    dut.expect_exact("BOOT 1.3.0", timeout=420)
    dut.expect_exact("BOOT 1.1.0", timeout=30)
    message, runs = status("failed", "1.3.0", 60)
    assert ("restarted before" if esp32 else "stopped") in message and runs == "1.1.0", message

    # It crashes before setup(): nothing of the sketch runs, and the loader goes back.
    deploy("1.3.1")
    dut.expect(r"RESTARTING [^\r\n]*\r?\n", timeout=420)
    stopped = time.time()
    dut.expect_exact("BOOT 1.1.0", timeout=90)
    print(f"1.3.1: back after {time.time() - stopped:.0f} s")
    message, runs = status("failed", "1.3.1", 60)
    assert "stopped" in message or "restarted before" in message, message
    assert runs == "1.1.0"

    # The version in it was not raised.
    deploy("1.4.0")
    dut.expect_exact("BOOT 1.4.0", timeout=420)
    dut.expect_exact("BOOT 1.1.0", timeout=60)
    assert "says it is 1.0.0, not 1.4.0" in status("failed", "1.4.0", 60)[0]

    # Not firmware, and firmware cut short.
    deploy("1.4.1", b"hello" * 1000)
    message = status("failed", "1.4.1", 90)[0]
    assert "firmware for this" in message, message
    deploy("1.4.2", bins["1.5.0"][:len(bins["1.5.0"]) // 5])
    message = status("failed", "1.4.2", 90)[0]
    assert ("firmware for this" if esp32 else "not whole") in message, message

    # And after all that, good firmware still goes in.
    deploy("1.5.0")
    print(dut.expect(r"RESTARTING [^\r\n]*\r?\n", timeout=420).group(0).decode())
    dut.expect_exact("BOOT 1.5.0", timeout=30)
    assert status("done", "1.5.0", 60) == ("", "1.5.0")
