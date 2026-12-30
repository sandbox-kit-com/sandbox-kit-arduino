"""SandboxKitKey: when it signs, what it signs, and how a key the server does not know gets known."""
import json
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

NOW = 1797584400  # a time the PC does not have


class Server(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    seen, known, drop, used = [], False, 1, set()

    def log_message(self, *a):
        pass

    def do_GET(self):
        Server.seen.append(("GET", self.path, None, dict(self.headers)))
        self.answer(200, {"epoch_ms": NOW * 1000})

    def do_POST(self):
        s = Server
        body = self.rfile.read(int(self.headers["Content-Length"])).decode()
        s.seen.append(("POST", self.path, body, dict(self.headers)))
        if not self.path.endswith("/hello"):
            return self.answer(200, {"next_sync": 60})
        signed = "X-Signature" in self.headers
        if signed and not s.known:
            return self.answer(401, {"error": "bad_signature", "message": "no registered certificate or key has this fingerprint"})
        if signed and self.headers["X-Signature"] in s.used:
            return self.answer(401, {"error": "bad_signature", "message": "this signature was already used (replay)"})
        s.used.add(self.headers.get("X-Signature"))
        if signed and s.drop:  # the answer is lost
            s.drop -= 1
            self.close_connection = True
            return
        s.known = True
        self.answer(200, {"device": "d1", "authentication": "key" if signed else "token", "temporary_token": "tt", "epoch_ms": NOW * 1000, "expires": "2026-12-18T09:10:00.000Z", "next_sync": 60})

    def answer(self, status, body):
        data = json.dumps(dict(body, ok=status < 400)).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def test_key(dut):
    s = Server
    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    dut.expect_exact("PORT?", timeout=20)
    dut.write(f"{server.server_port}\n")
    dut.expect_exact("KEY 1")
    dut.expect_exact("HELLO token", timeout=20)  # told the key, with the provisioning token
    # The answer to the first good one is lost. The connection was a used one, so the same request
    # goes again, and is refused as a replay: the device signs another one at once.
    assert b"ERROR" not in dut.expect(r"[\s\S]*?HELLO key", timeout=20).group(0)
    time, first, told, lost, again, taken = s.seen[:6]
    assert again[3] == lost[3]
    assert time[:2] == ("GET", "/v1/time")
    assert "X-Signature" not in told[3] and json.loads(told[2])["public_key"] == "PEM\nof the key\n"
    for one in (first, lost, taken):
        h = one[3]
        assert h["X-Device-Key"] == "f1" and abs(int(h["X-Signature-Time"]) - NOW) < 20
        assert h["X-Signature"] == f"{h['X-Signature'].split('|')[0]}|POST|/v1/w/w1/hello|{h['X-Signature-Time']}|<{len(one[2])}>"
        assert "public_key" not in one[2]
    assert len({r[3]["Idempotency-Key"] for r in (first, told, lost, taken)}) == 4, "each try is a request of its own"
