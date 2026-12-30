"""SandboxKitGateway: what goes up for the children, what comes down to them, and who is named."""
import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

NOW = 1797584400000
COMMAND = {"device": "thermo-a1", "commands": [{"id": "7", "name": "beep", "args": {"ms": 100}}], "last_command": 7}


class Server(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    seen, answers = [], [{"a1": dict(COMMAND, desired={"value": {"led": "on"}, "version": 3}), "b2": {"device": "child-b2"}}, {"a1": COMMAND}]

    def log_message(self, *a):
        pass

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        j = {"ok": True, "epoch_ms": NOW, "next_sync": 3600}
        if self.path.endswith("/hello"):
            j.update(device="gw", authentication="token", temporary_token="tt")
        else:
            Server.seen.append(body)
            if Server.answers and "children" in body:
                j["children"] = Server.answers.pop(0)
        data = json.dumps(j).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def wait(count):
    end = time.time() + 20
    while len(Server.seen) < count and time.time() < end:
        time.sleep(0.05)
    assert len(Server.seen) == count, Server.seen
    return Server.seen[-1]


def test_gateway(dut):
    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    dut.expect_exact("PORT?", timeout=20)
    dut.write(f"{server.server_port}\n")
    dut.expect_exact("SAME 1")
    dut.expect_exact("HELLO", timeout=20)
    first = wait(1)["children"]
    assert set(first) == {"a1", "b2"} and first["a1"]["hardware"] == "thermo" and "hardware" not in first["b2"]
    record = first["a1"]["records"]["cold"][0]
    assert record["t"] == 4 and abs(record["time"] - NOW) < 5000, "when it was heard, in the server's time"
    assert first["b2"]["records"]["cold"][0]["t"] == 5 and first["b2"]["events"][0]["type"] == "button.pressed"
    dut.expect_exact("DESIRED on")
    dut.expect_exact("BEEP")
    second = wait(2)["children"]
    assert second["a1"]["results"][0]["result"] == {"beeped": 100} and second["a1"]["reported"] == {"led": "on"}
    assert second["a1"]["have"] == {"desired": 3, "commands": 7} and set(second["b2"]) <= {"have"}
    # The same command again is not run again. Not heard for a minute: not named, so that it goes offline.
    dut.write("quiet\n")
    third = wait(3)
    assert third["records"]["room"][0]["n"] == 1 and "children" not in third
    dut.write("heard\n")
    assert set(wait(4)["children"]) == {"b2"}
    Server.answers.append({"a1": {"error": "conflict", "message": "it says hello itself"}})
    dut.write("log\n")
    assert b"BEEP" not in dut.expect(r"[\s\S]*?CHILD conflict", timeout=20).group(0)
    assert wait(5)["children"]["a1"]["logs"][0]["message"] == "hi"
