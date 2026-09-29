"""End-to-end TCP checks against the dedicated local GameNotify database."""

import json
import auth_test_support as auth_support
import os
import socket
import struct
import subprocess
import sys
import time
import uuid
from datetime import datetime, timedelta, timezone
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / "local-config" / "db.json"
BUILD = Path(os.environ.get("GAMENOTIFY_BUILD_DIR", str(ROOT / "build-ninja")))
SERVER = BUILD / "gamenotify_server.exe"
DESKTOP_TEST = BUILD / "gamenotify_desktop_flow_test.exe"


def frame(value):
    payload = json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return struct.pack("!I", len(payload)) + payload


def read_exact(peer, size):
    data = bytearray()
    while len(data) < size:
        chunk = peer.recv(size - len(data))
        if not chunk:
            raise AssertionError("connection closed before complete response")
        data.extend(chunk)
    return bytes(data)


def receive(peer):
    size = struct.unpack("!I", read_exact(peer, 4))[0]
    assert 0 < size <= 1024 * 1024, size
    return json.loads(read_exact(peer, size).decode("utf-8"))


def request(op, data, request_id=None):
    return {"request_id": request_id or str(uuid.uuid4()), "op": op, "data": data}


def exchange(peer, value):
    peer.sendall(frame(auth_support.bind(peer, value)))
    result = receive(peer)
    assert result["request_id"] == value["request_id"], result
    assert isinstance(result["ok"], bool) and "code" in result, result
    return result


def new_peer(port):
    return auth_support.peer_at(port)


def expect_protocol_error(port, wire):
    with new_peer(port) as peer:
        peer.sendall(wire)
        response = receive(peer)
        assert response["ok"] is False and response["code"] == "PROTOCOL_ERROR", response
        assert peer.recv(1) == b"", "protocol error did not close connection"


def main():
    if not CONFIG.is_file() or not SERVER.is_file() or not DESKTOP_TEST.is_file():
        raise SystemExit("Create local-config/db.json and build the server and desktop test targets first.")
    config = json.loads(CONFIG.read_text(encoding="utf-8-sig"))
    if not config.get("db_user") or config.get("db_password") == "REPLACE_LOCALLY":
        raise SystemExit("Configure the dedicated database account in local-config/db.json.")
    env = os.environ.copy()
    env["GAMENOTIFY_SCHEDULER"] = "mysql"
    env.update(
        GAMENOTIFY_DB_USER=str(config["db_user"]),
        GAMENOTIFY_DB_PASSWORD=str(config["db_password"]),
        GAMENOTIFY_DB_HOST=str(config["db_host"]),
        GAMENOTIFY_DB_PORT=str(config["db_port"]),
        GAMENOTIFY_DB_NAME=str(config["db_name"]),
    )
    env["PATH"] = os.pathsep.join((str(config["qt_bin"]), str(config["mysql_lib"]), env["PATH"]))
    auth_support.prepare_admin(env)
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    server = subprocess.Popen(
        [str(SERVER), str(port)], cwd=ROOT, env=env,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    try:
        for _ in range(50):
            try:
                with new_peer(port):
                    break
            except OSError:
                if server.poll() is not None:
                    raise AssertionError("server exited before listening")
                time.sleep(0.1)
        else:
            raise AssertionError("server did not listen within five seconds")

        with new_peer(port) as peer:
            when = (datetime.now(timezone.utc) + timedelta(days=1)).isoformat(timespec="milliseconds").replace("+00:00", "Z")
            create = request("create_notice", {
                "title": "阶段二 TCP 验证", "body": "分帧、重复请求和取消",
                "execute_at": when, "player_ids": ["1001", "1002"],
            })
            created = exchange(peer, create)
            assert created["ok"] and created["data"]["status"] == "scheduled", created
            notice_id = created["data"]["id"]
            second_create = request("create_notice", {
                "title": "阶段二列表验证", "body": "分页游标测试",
                "execute_at": when, "player_ids": ["1001"],
            })
            second_created = exchange(peer, second_create)
            assert second_created["ok"], second_created
            second_id = second_created["data"]["id"]
            page = exchange(peer, request("list_notices", {
                "limit": 1, "before_id": str(int(second_id) + 1),
            }))["data"]
            assert page["notices"][0]["id"] == second_id and page["has_more"], page
            older = exchange(peer, request("list_notices", {
                "limit": 1, "before_id": page["next_before_id"],
            }))["data"]
            assert older["notices"][0]["id"] == notice_id, older
            repeated = exchange(peer, create)
            assert repeated["ok"] and repeated["data"]["duplicate_request"] is True, repeated
            conflict = json.loads(json.dumps(create))
            conflict["data"]["body"] = "冲突内容"
            conflict_result = exchange(peer, conflict)
            assert conflict_result["code"] == "REQUEST_CONFLICT", conflict_result

            split = request("get_notice", {"notice_id": notice_id})
            wire = frame(auth_support.bind(peer, split))
            peer.sendall(wire[:2])
            time.sleep(0.05)
            peer.sendall(wire[2:])
            assert receive(peer)["data"]["id"] == notice_id

            first = request("get_notice", {"notice_id": notice_id})
            second = request("get_notice", {"notice_id": notice_id})
            peer.sendall(frame(auth_support.bind(peer, first)) + frame(auth_support.bind(peer, second)))
            responses = (receive(peer), receive(peer))
            assert {item["request_id"] for item in responses} == {first["request_id"], second["request_id"]}
            assert all(item["ok"] for item in responses)

            canceled = exchange(peer, request("cancel_notice", {"notice_id": notice_id}))
            assert canceled["ok"] and canceled["data"]["status"] == "canceled", canceled
            second_canceled = exchange(peer, request("cancel_notice", {"notice_id": second_id}))
            assert second_canceled["ok"] and second_canceled["data"]["status"] == "canceled", second_canceled
            assert exchange(peer, request("get_notice", {"notice_id": notice_id}))["data"]["status"] == "canceled"
            inbox = exchange(peer, request("list_inbox", {"player_id": "1001", "limit": 5}))
            assert inbox["ok"] and isinstance(inbox["data"]["messages"], list) and \
                isinstance(inbox["data"]["has_more"], bool), inbox
            invalid = exchange(peer, request("get_notice", {"notice_id": 1}))
            assert invalid["code"] == "INVALID_INPUT", invalid
            print("PASS TCP create/retry/conflict/get/cancel, notice list cursor and inbox shape")
            print("PASS split and coalesced frames with request_id correlation")

        with new_peer(port) as healthy:
            assert exchange(healthy, request("get_notice", {"notice_id": notice_id}))["ok"]
        peer = new_peer(port)
        peer.sendall(frame(auth_support.bind(peer, request("get_notice", {"notice_id": notice_id}))))
        peer.close()
        with new_peer(port) as healthy:
            assert exchange(healthy, request("get_notice", {"notice_id": notice_id}))["ok"]
        print("PASS disconnected client does not break later requests")

        expect_protocol_error(port, struct.pack("!I", 1) + b"{")
        expect_protocol_error(port, b"\x00\x00\x00\x00")
        expect_protocol_error(port, struct.pack("!I", 1024 * 1024 + 1))
        print("PASS malformed JSON, zero-length and oversized frames close the connection")

        desktop_env = env.copy()
        desktop_env["QT_QPA_PLATFORM"] = os.environ.get("GAMENOTIFY_QPA_PLATFORM", "offscreen")
        desktop = subprocess.run(
            [str(DESKTOP_TEST), str(port)], cwd=ROOT, env=desktop_env,
            capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=45,
        )
        assert desktop.returncode == 0, f"desktop exit={desktop.returncode}\n{desktop.stdout}{desktop.stderr}"
        print(desktop.stdout.strip())

        with new_peer(port) as peer:
            due_at = (datetime.now(timezone.utc) - timedelta(seconds=30)).isoformat(
                timespec="milliseconds"
            ).replace("+00:00", "Z")
            due = []
            for ordinal in (1, 2):
                item = exchange(peer, request("create_notice", {
                    "title": f"阶段二信箱分页 {ordinal}", "body": "游标翻页验证",
                    "execute_at": due_at, "player_ids": ["1001"],
                }))
                assert item["ok"], item
                due.append(item["data"]["id"])
            processed = exchange(peer, request("run_due", {"limit": 100}))
            assert processed["ok"], processed
            for notice_id in due:
                notice = exchange(peer, request("get_notice", {"notice_id": notice_id}))
                assert notice["data"]["status"] == "succeeded", notice
            newest = exchange(peer, request("list_inbox", {"player_id": "1001", "limit": 1}))
            assert newest["ok"], newest
            page = newest["data"]
            assert page["has_more"] and page["messages"][0]["notice_id"] == due[1], page
            older = exchange(peer, request("list_inbox", {
                "player_id": "1001", "limit": 1, "before_id": page["next_before_id"],
            }))
            assert older["ok"] and older["data"]["messages"][0]["notice_id"] == due[0], older
            invalid_cursor = exchange(peer, request("list_inbox", {
                "player_id": "1001", "before_id": "0",
            }))
            assert invalid_cursor["code"] == "INVALID_INPUT", invalid_cursor
            print("PASS inbox cursor pages, manual due processing and invalid cursor")
    finally:
        server.terminate()
        try:
            server.communicate(timeout=8)
        except subprocess.TimeoutExpired:
            server.kill()
            server.communicate()
        if server.returncode not in (0, 1):
            print(f"Server exit code: {server.returncode}", file=sys.stderr)


if __name__ == "__main__":
    main()
