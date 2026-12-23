"""SandboxKitOta: the whole way of an update, and every way it goes wrong."""
import json
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

RUN = {"now": ""}
#          deployment, version, what is wrong
OFFERS = {
    "good": (1, "1.1.0", ""), "good-new": (1, "1.1.0", ""), "good-again": (1, "1.1.0", ""),
    "signature": (2, "1.2.0", "signature"), "sha": (3, "1.2.0", "sha"), "big": (4, "1.2.0", "big"),
    "cut": (5, "1.2.0", "cut"), "cut-later": (6, "1.2.0", "cut"),
    "crash": (7, "1.3.0", ""), "crash-new": (7, "1.3.0", ""), "crash-back": (7, "1.3.0", ""), "crash-again": (7, "1.3.0", ""),
    "forgot": (8, "1.4.0", ""), "forgot-new": (8, "1.4.0", ""), "forgot-back": (8, "1.4.0", ""),
}
SIZE = 50000


class Server(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    reports, downloads, version, greeted, waits = [], [], None, False, []

    def log_message(self, *a):
        pass

    def answer(self, body, type="application/json", length=None):
        self.send_response(200)
        self.send_header("Content-Type", type)
        self.send_header("Content-Length", str(length or len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        s, body = Server, json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        out = {"ok": True, "next_sync": 0.2}
        if self.path.endswith("/hello"):
            s.version = body["firmware_version"]
            out.update(device="d1", authentication="none", temporary_token="tt_1", epoch_ms=1797584400000, expires="2026-12-18T09:10:00.000Z")
            s.greeted = True
        elif s.greeted:
            s.greeted = False
            s.waits.append((RUN["now"], "can_wait" in body))
        if "firmware_status" in body:
            r = body["firmware_status"]
            s.reports.append((RUN["now"], r["status"], r["version"], r["message"]))
        deployment, version, wrong = OFFERS[RUN["now"]]
        if version != s.version:
            out["firmware"] = {"update": True, "firmware": {
                "deployment": str(deployment), "version": version, "size": 200000 if wrong == "big" else SIZE,
                "sha256": ("bad" if wrong == "sha" else "abc").ljust(64, "0"), "signature": "by-ANOTHER" if wrong == "signature" else "by-KEY"}}
        self.answer(json.dumps(out).encode())

    def do_GET(self):
        s = Server
        assert self.path == "/v1/w/w1/device/firmware?download=1"
        assert self.headers["Authorization"] == "Bearer tt_1"
        s.downloads.append((RUN["now"], self.client_address))
        _, version, wrong = OFFERS[RUN["now"]]
        data = version.encode().ljust(SIZE, b"\0")
        if wrong == "cut":
            self.answer(data[:20000], "application/octet-stream", SIZE)
            self.close_connection = True
        else:
            self.answer(data, "application/octet-stream")


def test_ota(dut):
    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    dut.expect_exact("PORT?", timeout=20)
    dut.write(f"{server.server_port}\n")
    ran = {}
    for _ in OFFERS:
        m = dut.expect(r"RUN (\S+) (\S+) trial=(\d)", timeout=30)
        name = m.group(1).decode()
        RUN["now"] = name
        dut.write("g")
        m2 = dut.expect(r"(STOP|NOT BEGUN) restarted=(\d)([^\r\n]*)\n", timeout=30)
        ran[name] = (m.group(2).decode(), m.group(3) == b"1", m2.group(2) == b"1", m2.group(3).decode().strip())
    dut.expect_exact("END")
    print(json.dumps(ran, indent=1), *Server.reports, sep="\n")

    of = lambda name: [r[1:] for r in Server.reports if r[0] == name]
    loads = [d[0] for d in Server.downloads]
    # The whole way: asked twice (the sketch said no first), reported, restarted, kept, done; then quiet.
    assert of("good") == [("downloading", "1.1.0", ""), ("installing", "1.1.0", "")]
    assert ran["good"] == ("1.0.0", False, True, "busy=1 progress=100 note=t1 1.1.0")
    assert of("good-new") == [("done", "1.1.0", "")]
    assert ran["good-new"] == ("1.1.0", True, False, "busy=0 progress=100 note=")
    assert of("good-again") == []
    assert ("good-new", False) in Server.waits, "on trial the answer is needed at once"
    assert ("good-again", True) in Server.waits
    # What cannot work is refused once, and not tried again.
    assert [r[0] for r in of("signature")] == ["failed"] and "signature" in of("signature")[0][2]
    assert "signature" not in loads, "not even downloaded"
    assert [r[0] for r in of("sha")] == ["downloading", "failed"] and loads.count("sha") == 1
    assert [r[0] for r in of("big")] == ["downloading", "failed"] and "big" not in loads
    # A cut download is not a failure of the firmware: tried again, later.
    assert [r[0] for r in of("cut")] == ["downloading"] and loads.count("cut") == 1
    # Restarted on trial: the firmware before is back, says so, and does not install it again.
    assert ran["crash-back"][0] == "1.1.0" and ran["crash-back"][3].endswith("note=b7 1.3.0")
    assert of("crash-back") == [("failed", "1.3.0", "the new firmware restarted before it reached the server")]
    assert of("crash-again") == [] and "crash-back" not in loads and "crash-again" not in loads
    # The version in the sketch was not raised.
    assert ran["forgot-new"] == ("1.4.0", True, True, "")
    assert [r[0] for r in of("forgot-back")] == ["failed"] and "says it is 1.1.0, not 1.4.0" in of("forgot-back")[0][2]
    assert "forgot-back" not in loads
