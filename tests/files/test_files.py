"""SandboxKitFiles: what goes over the wire, and what goes wrong on the way."""
import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

PHOTO = bytes((i * 7 + i // 251) & 255 for i in range(30000))


class Server(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    requests, files, keys, results = [], {}, set(), []
    token, tokens, lose, half, busy, waiting, command = None, 0, 0, 0, 0, 0, None

    def log_message(self, *a):
        pass

    def handle_one_request(self):
        try:
            super().handle_one_request()
        except ConnectionError:
            self.close_connection = True

    def answer(self, status, body=None, data=None, retry=None):
        data = json.dumps(dict(body or {}, ok=status < 400)).encode() if data is None else data
        self.send_response(status)
        self.send_header("Content-Length", str(len(data)))
        if retry:
            self.send_header("Retry-After", retry)
        self.end_headers()
        if Server.half and self.command == "GET":
            Server.half -= 1
            data = data[:len(data) // 2]
            self.close_connection = True
        self.wfile.write(data)

    def do(self):
        s, u = Server, urlsplit(self.path)
        path, q = u.path[len("/v1/w/w1"):], {k: v[0] for k, v in parse_qs(u.query).items()}
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        if len(body) < int(self.headers.get("Content-Length") or 0):
            self.close_connection = True  # cut off halfway: nothing is kept
            return
        s.requests.append((self.command, path, q, dict(self.headers)))
        if path == "/hello":
            s.tokens += 1
            s.token = f"tt_{s.tokens}"
            return self.answer(200, {"device": "d1", "authentication": "none", "temporary_token": s.token, "epoch_ms": 1797584400000, "expires": "2026-12-18T09:10:00.000Z", "next_sync": 0})
        if self.headers["Authorization"] != f"Bearer {s.token}":
            return self.answer(401, {"error": "unknown_token", "message": "it ended"})
        if path == "/sync":
            sent, out = json.loads(body), {"next_sync": 0}
            s.results += sent.get("results", [])
            if sent.get("can_wait"):
                s.waiting = me = len(s.requests)
                for _ in range(100):
                    if s.command or s.waiting != me:
                        break
                    time.sleep(0.05)
                if s.waiting != me:  # the device cut this one, and asked again
                    self.close_connection = True
                    return
                s.waiting = 0
            if s.command:
                out["commands"], out["last_command"], s.command = [{"id": "1", "name": s.command, "args": {}}], 1, None
            return self.answer(200, out)
        s.waiting = 0
        if s.busy:
            s.busy -= 1
            return self.answer(503, {"error": "busy", "message": "later"}, retry="1")
        name = path.removeprefix("/device").removeprefix("/files").removeprefix("/")
        show = lambda n: {"name": n, "version": len(s.files[n]), "type": s.files[n][-1][1], "size": len(s.files[n][-1][0]), "meta": s.files[n][-1][2]}
        if self.command == "PUT":
            assert path.startswith("/device/files/")
            if self.headers["Idempotency-Key"] not in s.keys:
                s.keys.add(self.headers["Idempotency-Key"])
                s.files.setdefault(name, []).append((body, self.headers["Content-Type"], json.loads(self.headers.get("X-File-Meta") or "{}")))
            if s.lose:
                s.lose -= 1
                self.close_connection = True
                return
            return self.answer(201, {"file": show(name)})
        if not name:
            names = sorted(n for n in s.files if n.startswith(q.get("prefix", "")) and n > q.get("cursor", ""))
            page = names[:int(q["limit"])]
            return self.answer(200, {"files": [show(n) for n in page], "next_cursor": page[-1] if len(names) > len(page) else None})
        if name not in s.files:
            return self.answer(404, {"error": "not_found", "message": "no such file"})
        if self.command == "DELETE":
            del s.files[name]
            return self.answer(200)
        if q.get("info"):
            return self.answer(200, {"file": show(name)})
        self.answer(200, data=s.files[name][int(q.get("version", 0)) - 1][0])

    do_GET = do_POST = do_PUT = do_DELETE = do


def test_files(dut):
    s = Server
    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    dut.expect_exact("PORT?", timeout=20)
    dut.write(f"{server.server_port}\n")

    def do(word, want="1 0"):
        dut.write(word + "\n")
        dut.expect_exact(f"SAID {word} {want}", timeout=30)

    def waiting():
        end = time.time() + 10
        while not s.waiting:
            assert time.time() < end, "the device does not go on"
            time.sleep(0.02)

    # While it waits for instructions, and it goes on waiting afterwards.
    waiting()
    do("put")
    assert s.files["cam1/latest.jpg"] == [(PHOTO, "image/jpeg", {})]
    waiting()
    do("meta")
    assert s.files["note"] == [("こんにちは".encode(), "text/x-note", {"place": '玄関 "1" 😀'})]
    dut.write("open\n")
    dut.expect_exact("REWOUND 1")
    dut.expect_exact("SAID open 1")
    assert s.files["open.png"][0][:2] == (PHOTO, "image/png")

    dut.write("get\n")
    dut.expect_exact("SAME 1 30000")
    dut.expect_exact("SAID get 1")
    for word in ("text", "print"):
        dut.write(word + "\n")
        dut.expect_exact("TEXT こんにちは".encode())
        dut.expect_exact(f"SAID {word} 1")
    assert s.requests[-1][2] == {"version": "1"} or any(r[2] == {"version": "1"} for r in s.requests)
    dut.write("info\n")
    dut.expect_exact("INFO note v1 text/x-note 15 {")
    dut.expect_exact("SAID info 1")
    for i in range(12):
        s.files[f"many/{i:02}"] = [(b"x", "text/plain", {})]
    dut.write("list\n")
    for i in range(12):
        dut.expect_exact(f"FILE many/{i:02}")
    dut.expect_exact("SAID list 1")
    dut.write("first\n")
    dut.expect_exact("FILE cam1/latest.jpg")
    dut.expect_exact("SAID first 1")

    # An answer that was lost: sent again, and still one version.
    s.lose = 2
    before = len(s.requests)
    do("put")
    puts = [r[3]["Idempotency-Key"] for r in s.requests[before:] if r[0] == "PUT"]
    assert len(puts) == 3 and len(set(puts)) == 1 and len(s.files["cam1/latest.jpg"]) == 2
    s.lose = 1
    dut.write("open\n")
    dut.expect_exact("REWOUND 2")
    dut.expect_exact("SAID open 1")
    assert s.files["open.png"][1][0] == PHOTO
    s.lose = 3
    do("put", "0 0 network")
    # Cut halfway down: into the memory it starts again, on paper it cannot.
    s.half = 1
    dut.write("get\n")
    dut.expect_exact("SAME 1 30000")
    dut.expect_exact("SAID get 1")
    waiting()
    s.half = 1
    dut.write("print\n")
    dut.expect_exact("SAID print 0 0 network", timeout=20)
    s.busy = 1
    do("remove")
    assert "note" not in s.files
    # The token ended: one hello, and on.
    s.token, hellos = "tt_other", s.tokens
    do("put")
    assert s.tokens == hellos + 1

    do("small", "0 0 no_room")
    do("broken", "0 0 unreadable")
    do("missing", "0 404 not_found")
    before = len([r for r in s.requests if r[0] == "PUT"])
    do("name", "0 0 invalid_name")
    assert "broken.png" not in s.files and len([r for r in s.requests if r[0] == "PUT"]) == before

    # Inside a command: the file is there before the result.
    waiting()
    s.command = "photo"
    end = time.time() + 20
    while not s.results and time.time() < end:
        time.sleep(0.05)
    assert [(r["id"], r["status"], r["result"]) for r in s.results] == [("1", "done", {"file": "cam1/command.jpg"})]
    assert s.files["cam1/command.jpg"][0][0] == PHOTO
    do("stopped", "0 0 stopped")
