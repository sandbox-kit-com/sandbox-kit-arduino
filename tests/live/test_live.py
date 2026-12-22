"""A device against a real server, through a proxy that loses answers.

SANDBOX_KIT_URL=http://127.0.0.1:8799/v1/w/<ID> uv run pytest live   (the workspace has a channel "room")
"""
import http.client
import json
import os
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread
from urllib.parse import urlsplit

import pexpect
import pytest

URL = os.environ.get("SANDBOX_KIT_URL", "")


def call(method, path, body=None, token=None):
    u = urlsplit(URL)
    c = (http.client.HTTPSConnection if u.scheme == "https" else http.client.HTTPConnection)(u.netloc, timeout=30)
    headers = {"Content-Type": "application/json"} | ({"Authorization": f"Bearer {token}"} if token else {})
    c.request(method, u.path + path, json.dumps(body) if body is not None else None, headers)
    r = c.getresponse()
    data = json.loads(r.read())
    assert r.status < 300, (path, data)
    return data


class Proxy(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    lose = None  # a word: the answer of the next request with it in the body or path is lost
    lost = 0

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        u = urlsplit(URL)
        c = (http.client.HTTPSConnection if u.scheme == "https" else http.client.HTTPConnection)(u.netloc, timeout=40)
        keep = {k: v for k, v in self.headers.items() if k.lower() in ("authorization", "idempotency-key", "content-type")}
        c.request("POST", self.path, body, keep)
        r = c.getresponse()
        data = r.read()
        if Proxy.lose and Proxy.lose in self.path + body.decode():
            Proxy.lose = None
            Proxy.lost += 1
            self.close_connection = True
            return
        self.send_response(r.status)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


@pytest.mark.skipif(not URL, reason="SANDBOX_KIT_URL is not set")
def test_live(dut):
    proxy = ThreadingHTTPServer(("127.0.0.1", 0), Proxy)
    Thread(target=proxy.serve_forever, daemon=True).start()
    hardware = f"host-{int(time.time())}"
    dut.expect_exact("URL?", timeout=20)
    Proxy.lose = '"records"'
    dut.write(f"http://127.0.0.1:{proxy.server_port}{urlsplit(URL).path} {hardware}\n")
    dut.expect_exact("BEGIN 1")
    name = dut.expect(r"HELLO (\S+) none").group(1).decode()
    remote = call("POST", "/hello", {"hardware_id": hardware + "-remote"})["temporary_token"]
    time.sleep(3)
    assert Proxy.lost == 1
    records = call("GET", f"/channels/room/records?device={name}")["records"]
    assert [r["values"]["temperature"] for r in records] == [21.5], "taken once, though it was sent twice"

    # Active from now on: instructions arrive while it waits.
    call("POST", f"/devices/{name}/state/set", {"led": "on"}, remote)
    dut.expect_exact("LED on", timeout=80)  # 60 s, and up to a fifth more
    time.sleep(2)
    assert call("GET", f"/devices/{name}/state", token=remote)["reported"] == {"led": "on"}

    Proxy.lose = "/sync"
    started = time.time()
    command = call("POST", f"/devices/{name}/commands", {"name": "beep", "args": {"ms": 100}}, remote)["commands"][0]["id"]
    dut.expect_exact("BEEP 100", timeout=20)
    assert time.time() - started < 6
    for _ in range(50):
        c = call("GET", f"/devices/{name}/commands/{command}", token=remote)["command"]
        if c["status"] == "done":
            break
        time.sleep(0.1)
    assert (c["status"], c["result"]) == ("done", {"beeped": 100})
    assert Proxy.lost == 2
    with pytest.raises(pexpect.TIMEOUT):  # handed over twice, run once
        dut.expect_exact("BEEP", timeout=3)
