"""SandboxKitHttp: every way a server may answer, and never holding up loop()."""
import socket
import threading
import time


class Server:
    def __init__(self):
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        self.requests = []  # (connection number, path, headers, body)
        self.connections = 0
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            c, _ = self.listener.accept()
            self.connections += 1
            threading.Thread(target=self.serve, args=(c, self.connections), daemon=True).start()

    def serve(self, c, number):
        try:
            self.talk(c, number)
        except ConnectionError:
            pass  # the sketch gave the connection up

    def talk(self, c, number):
        f = c.makefile("rb")
        served = 0
        while line := f.readline():
            path = line.split()[1].decode()
            headers = {}
            while (h := f.readline().strip()):
                k, v = h.decode().split(": ", 1)
                headers[k.lower()] = v
            body = f.read(int(headers["content-length"]))
            if path == "/base/drop" and served:
                break  # closes a kept connection without reading this request, as servers do
            self.requests.append((number, path, headers, body))
            served += 1
            if not self.answer(c, path):
                break
        # The makefile shares the socket: both must go for the connection to close.
        f.close()
        c.close()

    def answer(self, c, path):
        ok = b"HTTP/1.1 200 OK\r\n"
        text = b'{"ok":true}'
        plain = ok + b"Content-Length: %d\r\n\r\n" % len(text) + text
        case = path.removeprefix("/base/").removeprefix("channels/")
        if case in ("plain", "drop"):
            c.sendall(plain)
        elif case == "chunked":
            c.sendall(ok + b"Transfer-Encoding: chunked\r\n\r\n")
            for part in (b'{"ok":', b"true,", b'"n":"' + b"y" * 700 + b'"}'):
                c.sendall(b"%x;ext=1\r\n" % len(part) + part[:3])
                time.sleep(0.02)
                c.sendall(part[3:] + b"\r\n")
            c.sendall(b"0\r\nX-Trailer: 1\r\n\r\n")
        elif case == "continue":
            c.sendall(b"HTTP/1.1 100 Continue\r\n\r\n" + plain)
        elif case == "until-close":
            c.sendall(ok + b"\r\n" + text)
            return False
        elif case == "truncated":
            c.sendall(ok + b"Content-Length: 100\r\n\r\n" + text)
            return False
        elif case == "slow":
            time.sleep(1)
            for i in range(len(plain)):
                c.sendall(plain[i:i + 1])
        elif case == "short":
            c.sendall(ok + b"Keep-Alive: timeout=2, max=100\r\nContent-Length: %d\r\n\r\n" % len(text) + text)
        elif case == "busy":
            c.sendall(b"HTTP/1.1 429 Too Many Requests\r\nRetry-After: 30\r\nConnection: close\r\nContent-Length: %d\r\n\r\n" % len(text) + text)
            return False
        elif case == "too-long":
            c.sendall(ok + b"Content-Length: 9000\r\n\r\n" + b"z" * 9000)
        return True


def test_http(dut):
    server = Server()
    dut.expect_exact("PORT?", timeout=20)
    dut.write(f"{server.port}\n")
    got = []
    while True:
        m = dut.expect(r"CASE /(\S+) (\w+) status=(\d+) length=(\d+) end=(\S+) retry=(-?\d+) blocked=(\w+)|JSON", timeout=30)
        if m.group(1) is None:
            break
        got.append(tuple(g.decode() for g in m.groups()))
    line = dut.expect(r" ([^\r\n]*)\r?\n").group(1).decode()
    assert line == r'25.3 -0.25 -7 0 null 1797584400000 200 -9223372036854775808 true null "a\"b\\\u000a"'
    dut.expect_exact('READ x}"y -12 3 7 0 1 0')
    dut.expect_exact("CUT 2 0")  # cut inside the last value: only `"` or `""` of it is there
    dut.expect_exact("SENDER 1 0 200 429")
    sent = [(r[1], r[2].get("authorization"), r[3]) for r in server.requests if "/channels/" in r[1]]
    assert sent == [("/base/channels/plain", "Bearer ak_1", b'{"temperature":25.3}'), ("/base/channels/busy", "Bearer ak_1", b'{"place":"here"}')]
    assert got == [
        ("plain", "done", "200", "11", "ue}", "-1", "no"),
        ("chunked", "done", "200", "718", 'y"}', "-1", "no"),
        ("continue", "done", "200", "11", "ue}", "-1", "no"),
        ("until-close", "done", "200", "11", "ue}", "-1", "no"),
        ("plain", "done", "200", "11", "ue}", "-1", "no"),
        ("drop", "done", "200", "11", "ue}", "-1", "no"),
        ("truncated", "failed", "200", "11", "ue}", "-1", "no"),
        ("slow", "done", "200", "11", "ue}", "-1", "no"),
        ("short", "done", "200", "11", "ue}", "-1", "no"),
        ("plain", "done", "200", "11", "ue}", "-1", "no"),
        ("busy", "done", "429", "11", "ue}", "30", "no"),
        ("too-long", "failed", "200", got[11][3], got[11][4], "-1", "no"),
        ("plain", "done", "200", "11", "ue}", "-1", "no"),
    ]
    first = [r[0] for r in server.requests[:4]]
    assert first == [1, 1, 1, 1], "one connection is used again"
    short = [r[1] for r in server.requests].index("/base/short")
    assert server.requests[short + 1][0] != server.requests[short][0], "a connection the server is about to close is not used"
    _, path, headers, _ = server.requests[0]
    assert (path, headers["authorization"], headers["idempotency-key"], headers["host"]) == ("/base/plain", "Bearer tt_1", "k-1", f"127.0.0.1:{server.port}")
    assert len(server.requests[1][3]) == 3000
    assert [r[1] for r in server.requests].count("/base/drop") == 1, "sent once more on a new connection"
