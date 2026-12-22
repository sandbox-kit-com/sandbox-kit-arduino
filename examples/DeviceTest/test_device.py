"""Tests a real board, from writing the sketch to checking what it did. Needs arduino-cli.

    cp .env.example .env     (fill it in)
    uv run --env-file .env pytest --profile esp32
"""
import os
import time

import pexpect
import pytest
from sandbox_kit.iot_app import App


@pytest.fixture(scope="session")
def app():
    app = App(os.environ["IOT_URL"], key=os.environ["IOT_KEY"])
    yield app
    app.close()


@pytest.fixture
def device(dut):
    """The name of the board. dut writes the sketch before the first test; the tests after it find the board
    running, so the name is asked for. The \\s at the end waits for the whole name."""
    end = time.monotonic() + 60
    while True:
        dut.write("?")
        try:
            return dut.expect(r"I am (\S+)\s", timeout=2).group(1).decode()
        except pexpect.TIMEOUT:
            assert time.monotonic() < end, "the board did not connect in 60 s"


def test_wiring(app, device):
    c = app.command(device, "selftest").finished(timeout_ms=70000)
    assert c.status == "done", c.result
    assert c.result["free_heap"] > 100_000


def test_led(app, device):
    for led in ("off", "on", "off"):  # both ways, so that it cannot be so by chance
        app.set_desired(device, {"led": led})
        app.wait_state(device, {"led": led})


def test_it_comes_back_after_a_restart(app, device, dut):
    app.set_desired(device, {"led": "on"})
    app.wait_state(device, {"led": "on"})
    before = app.wait_record("room", lambda v: "uptime_s" in v)
    started = time.monotonic()
    assert app.command(device, "restart").finished(timeout_ms=70000).status == "done"

    # BOOT first: lines from before the restart are still to be read, and would match what follows.
    dut.expect_exact("BOOT", timeout=30)
    dut.expect_exact("I am " + device + "\r\n", timeout=60)  # the same name again
    # And it takes up the state asked for again. That is on the serial port: what the server knows
    # as reported may still be from before the restart.
    dut.expect_exact("LED on", timeout=70)
    app.wait_record("room", lambda v: v.get("uptime_s", 999) < 60, after=before)
    print("back after %.1f s" % (time.monotonic() - started))
