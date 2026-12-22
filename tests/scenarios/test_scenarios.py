"""The scenarios shared by every client library of Sandbox Kit (iot.json)."""


def test_scenarios(dut):
    text = dut.expect(r"RESULT (\d+) passed, (\d+) failed", timeout=60)
    assert int(text.group(1)) > 0
    assert int(text.group(2)) == 0
