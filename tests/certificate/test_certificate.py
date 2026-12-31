"""SandboxKitCertificate: when it asks for one, when it shows it, and what it does when it is refused."""
import json
import shutil
import subprocess
import threading
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

NOW = 1797584400  # a time the PC does not have
DAY = 86400
at = lambda t: datetime.fromtimestamp(t, timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.000Z")
paper = lambda name, start, end: {"fingerprint": name * 64, "not_before": at(NOW + start * DAY), "expires": at(NOW + end * DAY), "certificate": "PEM", "ca_certificate": "PEM"}

# What each hello has to show, what the server says, and its answer to the request that follows.
STEPS = [
    ("a", None, None),  # kept from before, and good for long
    ("a", "the certificate or key is revoked", None),
    ("f1", None, paper("b", -300, 60)),  # after two thirds already
    ("b", None, "busy"),
    ("b", None, paper("c", -300, -1)),  # ended
    ("f1", None, paper("d", 0, 365)),
    ("d", "the signature does not match (sign ...)", None),  # of another key
    ("f1", None, paper("e", 0, 365)),
    ("e", None, None),
]


class Server(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    shown, asked, wrong, step, synced = [], [], [], -1, 0

    def log_message(self, *a):
        pass

    def do_GET(self):
        self.answer(200, {"epoch_ms": NOW * 1000})

    def do_POST(self):
        s = Server
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if self.path.endswith("/hello"):
            s.step += 1
            _, why, _ = STEPS[min(s.step, len(STEPS) - 1)]
            s.shown.append((self.headers.get("X-Device-Cert") or self.headers["X-Device-Key"])[:2])
            s.synced = 0
            if why:
                return self.answer(401, {"error": "bad_signature", "message": why})
            return self.answer(200, {"device": "lamp", "authentication": "key", "temporary_token": "tt", "epoch_ms": NOW * 1000, "expires": at(NOW + 3600), "next_sync": 1})
        if self.path.endswith("/device/certificate"):
            given = STEPS[s.step][2]
            s.asked.append((s.step, self.headers["Authorization"], self.headers["Idempotency-Key"], body["csr"]))
            if given in (None, "busy"):
                return self.answer(503, {"error": "overloaded", "message": "try again"})
            return self.answer(201, given)
        s.synced += 1
        if s.synced == 1 or s.step >= len(STEPS) - 1:
            return self.answer(200, {"next_sync": 1})
        self.answer(401, {"error": "token_expired", "message": "say hello again"})

    def answer(self, status, body):
        data = json.dumps(dict(body, ok=status < 400)).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def test_certificate(dut):
    s = Server
    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    dut.expect_exact("PORT?", timeout=20)
    dut.write(f"{server.server_port}\n{'a' * 64} {(NOW - DAY) * 1000} {(NOW + 300 * DAY) * 1000}\n")
    dut.expect_exact("BEGIN 0 1 1")
    dut.expect_exact(f"KEEP {'b' * 64} {(NOW - 300 * DAY) * 1000} {(NOW + 60 * DAY) * 1000}", timeout=30)
    dut.expect_exact("ERROR 503 overloaded", timeout=30)
    for name in "cde":
        dut.expect_exact(f"KEEP {name * 64} ", timeout=30)
    dut.expect_exact("HELLO key", timeout=30)
    assert s.shown == [x[0] if x[0] == "f1" else x[0] * 2 for x in STEPS]
    assert [a[0] for a in s.asked] == [2, 3, 4, 5, 7]
    assert {a[1] for a in s.asked} == {"Bearer tt"} and len({a[2] for a in s.asked}) == 5
    if shutil.which("openssl"):  # somebody else reads the request
        r = subprocess.run(["openssl", "req", "-noout", "-subject", "-text"], input=s.asked[0][3], capture_output=True, text=True)
        assert r.returncode == 0 and "lamp" in r.stdout and "prime256v1" in r.stdout and "ecdsa-with-SHA256" in r.stdout, r
