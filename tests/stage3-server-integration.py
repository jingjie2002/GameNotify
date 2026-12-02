"""Process-level checks against the dedicated local GameNotify MySQL database."""

import json
import auth_test_support as auth_support
import os
import signal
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
BUSINESS_TEST = BUILD / "gamenotify_stage3_business_test.exe"


def frame(value):
    payload = json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return struct.pack("!I", len(payload)) + payload


def read_exact(peer, size):
    output = bytearray()
    while len(output) < size:
        chunk = peer.recv(size - len(output))
        if not chunk:
            raise AssertionError("connection closed before complete response")
        output.extend(chunk)
    return bytes(output)


def receive(peer):
    size = struct.unpack("!I", read_exact(peer, 4))[0]
    assert 0 < size <= 1024 * 1024, size
    return json.loads(read_exact(peer, size).decode("utf-8"))


def request(op, data):
    return {"request_id": str(uuid.uuid4()), "op": op, "data": data}


def exchange(peer, value):
    peer.sendall(frame(auth_support.bind(peer, value)))
    result = receive(peer)
    assert result["request_id"] == value["request_id"], result
    return result


def peer_at(port):
    return auth_support.peer_at(port)


def iso_at(when):
    return when.isoformat(timespec="milliseconds").replace("+00:00", "Z")


def create_notice(peer, title, when):
    result = exchange(peer, request("create_notice", {
        "title": title, "body": "阶段三进程验收", "execute_at": iso_at(when),
        "player_ids": ["1001"],
    }))
    assert result["ok"], result
    return result["data"]["id"]


def wait_status(peer, notice_id, status, seconds=12):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        result = exchange(peer, request("get_notice", {"notice_id": notice_id}))
        assert result["ok"], result
        if result["data"]["status"] == status:
            return result["data"]
        time.sleep(0.15)
    raise AssertionError(f"notice {notice_id} did not become {status}")


def launch(port, env, *, log=None):
    process = subprocess.Popen(
        [str(SERVER), str(port)], cwd=ROOT, env=env,
        stdout=log if log is not None else subprocess.PIPE,
        stderr=subprocess.STDOUT if log is not None else subprocess.PIPE,
        creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
    )
    try:
        for _ in range(60):
            try:
                with peer_at(port):
                    return process
            except OSError:
                if process.poll() is not None:
                    stdout, stderr = process.communicate()
                    raise AssertionError(f"server exited at startup: {process.returncode}, {stdout!r} {stderr!r}")
                time.sleep(0.1)
        raise AssertionError("server did not listen within six seconds")
    except BaseException:
        if process.poll() is None:
            process.kill()
            process.communicate(timeout=8)
        raise


def stop_gracefully(process):
    process.send_signal(signal.CTRL_BREAK_EVENT)
    stdout, stderr = process.communicate(timeout=12)
    assert process.returncode == 0, (process.returncode, stdout, stderr)


def main():
    if not CONFIG.is_file() or not SERVER.is_file() or not BUSINESS_TEST.is_file():
        raise SystemExit("Configure local-config/db.json and build server and stage 3 test targets.")
    config = json.loads(CONFIG.read_text(encoding="utf-8-sig"))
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

    direct = subprocess.run(
        [str(BUSINESS_TEST)], cwd=ROOT, env=env,
        capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=20,
    )
    assert direct.returncode == 0, direct.stdout + direct.stderr
    print(direct.stdout.strip(), flush=True)
    prepared = subprocess.run(
        [str(BUSINESS_TEST), "--prepare-recovery"], cwd=ROOT, env=env,
        capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=20,
    )
    assert prepared.returncode == 0, prepared.stdout + prepared.stderr
    crashed_id = prepared.stdout.strip()
    assert crashed_id.isdecimal(), prepared.stdout

    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    server = None
    try:
        server = launch(port, env)
        with peer_at(port) as peer:
            recovered = wait_status(peer, crashed_id, "succeeded")
            assert recovered["attempts"] == 2, recovered
            automatic_id = create_notice(
                peer, "阶段三自动调度", datetime.now(timezone.utc) + timedelta(seconds=1)
            )
            automatic = wait_status(peer, automatic_id, "succeeded")
            assert automatic["attempts"] == 1, automatic
            print("PASS startup lease recovery and automatic due delivery", flush=True)

            lost_request = request("create_notice", {
                "title": "阶段三响应丢失重试", "body": "同一业务请求 ID 跨进程保留",
                "execute_at": iso_at(datetime.now(timezone.utc) + timedelta(days=1)),
                "player_ids": ["1001"],
            })
            # Keep the authenticated connection alive until commit, then discard its unread response.
            # Disconnect now revokes requests that have not passed the session gate.
            dropped = peer_at(port)
            try:
                dropped.sendall(frame(auth_support.bind(dropped, lost_request)))
                lost_id = None
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline and lost_id is None:
                    listed = exchange(peer, request("list_notices", {"limit": 100}))
                    assert listed["ok"], listed
                    lost_id = next((item["id"] for item in listed["data"]["notices"]
                                    if item["request_id"] == lost_request["request_id"]), None)
                    if lost_id is None:
                        time.sleep(0.1)
                assert lost_id is not None, "create was not committed before discarding response"
            finally:
                dropped.close()

            locked_id = create_notice(
                peer, "阶段三队列容量", datetime.now(timezone.utc) + timedelta(days=1)
            )
            holder = subprocess.Popen(
                [str(BUSINESS_TEST), "--hold-lock", locked_id, "4"], cwd=ROOT, env=env,
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
            )
            try:
                assert holder.stdout.readline().strip() == "LOCKED", "test row lock was not acquired"
                queued = [request("cancel_notice", {"notice_id": locked_id}) for _ in range(65)]
                peer.sendall(b"".join(frame(auth_support.bind(peer, item)) for item in queued))
                responses = [receive(peer) for _ in queued]
                assert {item["request_id"] for item in responses} == {
                    item["request_id"] for item in queued
                }, "queue responses lost request correlation"
                assert sum(item["code"] == "SERVER_BUSY" for item in responses) >= 1, responses
                holder.communicate(timeout=10)
                assert holder.returncode == 0, "lock helper failed"
                assert exchange(peer, request("get_notice", {"notice_id": locked_id}))["ok"]
                print("PASS bounded request queue returns SERVER_BUSY and recovers", flush=True)
            finally:
                if holder.poll() is None:
                    holder.kill()
                    holder.communicate()

        with peer_at(port) as idle:
            idle.settimeout(75)
            started = time.monotonic()
            assert idle.recv(1) == b"", "idle connection was not closed"
            elapsed = time.monotonic() - started
            assert 55 <= elapsed <= 75, elapsed
        print(f"PASS idle connection closed after {elapsed:.1f}s", flush=True)

        with peer_at(port) as peer:
            shutdown_id = create_notice(
                peer, "阶段三退出回收", datetime.now(timezone.utc) + timedelta(days=1)
            )
            holder = subprocess.Popen(
                [str(BUSINESS_TEST), "--hold-lock", shutdown_id, "--until-released"], cwd=ROOT, env=env,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
            )
            try:
                assert holder.stdout.readline().strip() == "LOCKED", "shutdown lock was not acquired"
                queued = [request("cancel_notice", {"notice_id": shutdown_id}) for _ in range(65)]
                peer.sendall(b"".join(frame(auth_support.bind(peer, item)) for item in queued))
                assert receive(peer)["code"] == "SERVER_BUSY", "shutdown queue was not saturated"
                # A full application queue can precede the first worker reaching MySQL.
                cancel_sql = f"SELECT status,execution_version FROM notices WHERE id={int(shutdown_id)} FOR UPDATE"
                wait_deadline = time.monotonic() + 3
                while time.monotonic() < wait_deadline:
                    processes = auth_support.sql(env, "SHOW FULL PROCESSLIST")
                    if any(row.split("\t")[-1] == cancel_sql for row in processes):
                        break
                    time.sleep(0.05)
                else:
                    raise AssertionError("no cancellation reached the locked MySQL row before shutdown")
                assert holder.poll() is None, "the test lock holder exited before shutdown"
                server.send_signal(signal.CTRL_BREAK_EVENT)
                peer.settimeout(5)
                try:
                    assert peer.recv(1) == b"", "shutdown did not close the client connection"
                except ConnectionResetError:
                    pass
                try:
                    server.wait(timeout=0.25)
                except subprocess.TimeoutExpired:
                    pass
                else:
                    raise AssertionError(f"service exited {server.returncode} while a MySQL cancellation was blocked")
                holder.communicate(input="release\n", timeout=10)
                assert holder.returncode == 0, "shutdown lock helper failed"
                stdout, stderr = server.communicate(timeout=12)
                assert server.returncode == 0, (server.returncode, stdout, stderr)
                server = None
                assert auth_support.sql(env, f"SELECT status FROM notices WHERE id={int(shutdown_id)}") == ["canceled"], \
                    "the in-flight cancellation did not finish after the lock was released"
            finally:
                if holder.poll() is None:
                    holder.kill()
                    holder.wait(timeout=5)
        print("PASS graceful shutdown waits for in-flight database workers", flush=True)

        server = launch(port, env)
        with peer_at(port) as peer:
            restart_id = create_notice(
                peer, "阶段三重启后到期", datetime.now(timezone.utc) + timedelta(seconds=4)
            )
        stop_gracefully(server)
        server = None
        print("PASS Ctrl+Break graceful shutdown", flush=True)
        time.sleep(4.2)
        server = launch(port, env)
        with peer_at(port) as peer:
            restarted = wait_status(peer, restart_id, "succeeded")
            assert restarted["attempts"] == 1, restarted
            repeated = exchange(peer, lost_request)
            assert repeated["ok"] and repeated["data"]["duplicate_request"] and \
                repeated["data"]["id"] == lost_id, repeated
            retained = exchange(peer, request("get_notice", {"notice_id": automatic_id}))
            assert retained["data"]["status"] == "succeeded" and \
                retained["data"]["attempts"] == 1, retained
            inbox = exchange(peer, request("list_inbox", {"player_id": "1001", "limit": 100}))
            assert sum(item["notice_id"] == automatic_id for item in inbox["data"]["messages"]) == 1, inbox
        print("PASS scheduled notice delivered after server restart", flush=True)
        print("PASS previously completed delivery remains unique after restart", flush=True)
        print("PASS lost create response retries to the same notice after restart", flush=True)
        stop_gracefully(server)
        server = None
    finally:
        if server is not None:
            server.terminate()
            try:
                server.communicate(timeout=8)
            except subprocess.TimeoutExpired:
                server.kill()
                server.communicate()


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print(f"FAIL stage 3 integration: {error}", file=sys.stderr)
        raise
