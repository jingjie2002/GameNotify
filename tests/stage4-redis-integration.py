"""Use a private Redis process and key; never flush the user's Redis instance."""

import importlib.util
import json
import auth_test_support as auth_support
import os
import shutil
import socket
import subprocess
import time
import uuid
from datetime import datetime, timedelta, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("stage3", ROOT / "tests/stage3-server-integration.py")
support = importlib.util.module_from_spec(spec)
spec.loader.exec_module(support)


def environment():
    config = json.loads((ROOT / "local-config/db.json").read_text(encoding="utf-8-sig"))
    env = os.environ.copy()
    for source, target in (("db_user", "USER"), ("db_password", "PASSWORD"),
                           ("db_host", "HOST"), ("db_port", "PORT"), ("db_name", "NAME")):
        env["GAMENOTIFY_DB_" + target] = str(config[source])
    env["PATH"] = os.pathsep.join((config["qt_bin"], config["mysql_lib"], env["PATH"]))
    auth_support.prepare_admin(env)
    return env


def free_port():
    with socket.socket() as peer:
        peer.bind(("127.0.0.1", 0))
        return peer.getsockname()[1]


def redis_command(port, *parts):
    def read_reply(stream):
        kind = stream.read(1)
        line = stream.readline().rstrip(b"\r\n")
        if kind == b"+":
            return line.decode()
        if kind == b"-":
            raise AssertionError(f"Redis error: {line.decode()}")
        if kind == b":":
            return int(line)
        if kind == b"$":
            length = int(line)
            if length == -1:
                return None
            value = stream.read(length)
            assert stream.read(2) == b"\r\n"
            return value.decode()
        if kind == b"*":
            return [read_reply(stream) for _ in range(int(line))]
        raise AssertionError("invalid Redis reply")

    raw = [str(part).encode() for part in parts]
    wire = b"*" + str(len(raw)).encode() + b"\r\n" + b"".join(
        b"$" + str(len(part)).encode() + b"\r\n" + part + b"\r\n" for part in raw
    )
    with socket.create_connection(("127.0.0.1", port), timeout=2) as peer:
        peer.sendall(wire)
        with peer.makefile("rb") as stream:
            return read_reply(stream)


def start_redis(port):
    executable = shutil.which("redis-server")
    if not executable:
        raise RuntimeError("redis-server must be available on PATH")
    folder = ROOT / "out/build/redis-integration"
    folder.mkdir(parents=True, exist_ok=True)
    process = subprocess.Popen(
        [executable, "--bind", "127.0.0.1", "--port", str(port), "--save", "",
         "--appendonly", "no", "--dir", str(folder)], cwd=ROOT,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        creationflags=subprocess.CREATE_NO_WINDOW,
    )
    for _ in range(50):
        try:
            if redis_command(port, "PING") == "PONG":
                return process
        except OSError:
            if process.poll() is not None:
                raise AssertionError("private Redis exited at startup")
            time.sleep(0.1)
    raise AssertionError("private Redis did not start")


def terminate(process):
    if process is not None and process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=8)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def until(predicate, seconds=12):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.1)
    raise AssertionError("condition did not become true")


def stats(peer):
    result = support.exchange(peer, support.request("scheduler_stats", {}))
    assert result["ok"], result
    return result["data"]


def main():
    env = environment()
    redis_port, server_port = free_port(), free_port()
    key = "gamenotify:test:" + str(uuid.uuid4())
    env.update(GAMENOTIFY_SCHEDULER="redis", GAMENOTIFY_REDIS_HOST="127.0.0.1", GAMENOTIFY_REDIS_PORT=str(redis_port),
               GAMENOTIFY_REDIS_KEY=key, GAMENOTIFY_REDIS_PASSWORD="", GAMENOTIFY_REDIS_DB="0",
               GAMENOTIFY_SCHEDULER_TICK_MS="100", GAMENOTIFY_SYNC_INTERVAL_MS="400",
               GAMENOTIFY_REDIS_RETRY_MS="300", GAMENOTIFY_REDIS_TIMEOUT_MS="200")
    fixture = subprocess.run(
        [str(support.BUSINESS_TEST), "--prepare-backlog", "205"], cwd=ROOT, env=env,
        capture_output=True, text=True, timeout=30,
    )
    assert fixture.returncode == 0, fixture.stderr
    backlog = fixture.stdout.split()
    assert len(backlog) == 205 and all(item.isdecimal() for item in backlog)
    redis_process = server = None
    try:
        redis_process = start_redis(redis_port)
        server = support.launch(server_port, env)
        with support.peer_at(server_port) as peer:
            until(lambda: int(stats(peer).get("delivered", "0")) >= 205, 25)
            assert int(stats(peer)["sync_pages"]) >= 2
            for notice_id in backlog:
                notice = support.exchange(peer, support.request("get_notice", {"notice_id": notice_id}))
                assert notice["data"]["status"] == "succeeded" and notice["data"]["attempts"] == 1, notice
            print("PASS stable MySQL cursor rebuild includes 205 overdue notices", flush=True)

            future = lambda title: support.create_notice(peer, title, datetime.now(timezone.utc) + timedelta(days=1))
            canceled = future("阶段四取消残留")
            until(lambda: redis_command(redis_port, "ZSCORE", key, canceled) is not None)
            assert support.exchange(peer, support.request("cancel_notice", {"notice_id": canceled}))["ok"]
            until(lambda: redis_command(redis_port, "ZSCORE", key, canceled) is None)
            redis_command(redis_port, "ZADD", key, "0", canceled)
            until(lambda: redis_command(redis_port, "ZSCORE", key, canceled) is None)
            stale = future("阶段四旧分数")
            until(lambda: redis_command(redis_port, "ZSCORE", key, stale) is not None)
            redis_command(redis_port, "ZADD", key, "0", stale)
            until(lambda: float(redis_command(redis_port, "ZSCORE", key, stale) or "0") > time.time() * 1000)
            notice = support.exchange(peer, support.request("get_notice", {"notice_id": stale}))["data"]
            assert notice["status"] == "scheduled" and notice["attempts"] == 0, notice
            print("PASS canceled residual rejected and old score cannot execute future notice", flush=True)

            redis_command(redis_port, "DEL", key)
            until(lambda: redis_command(redis_port, "ZSCORE", key, stale) is not None)
            print("PASS deleted Redis key rebuilt from MySQL", flush=True)

            terminate(redis_process)
            redis_process = None
            until(lambda: stats(peer)["mode"] == "mysql_fallback")
            due = support.create_notice(peer, "阶段四断线降级", datetime.now(timezone.utc) - timedelta(seconds=1))
            support.wait_status(peer, due, "succeeded")
            during_outage = future("阶段四断线仍可创建")
            redis_process = start_redis(redis_port)
            until(lambda: stats(peer)["mode"] == "redis")
            until(lambda: redis_command(redis_port, "ZSCORE", key, during_outage) is not None)
            print("PASS Redis outage does not fail creation or delivery; recovery rebuilds", flush=True)

            redis_command(redis_port, "SET", key, "wrong-type")
            rejected = support.create_notice(peer, "阶段四写失败", datetime.now(timezone.utc) - timedelta(seconds=1))
            support.wait_status(peer, rejected, "succeeded")
            until(lambda: stats(peer)["mode"] == "mysql_fallback")
            redis_command(redis_port, "DEL", key)
            until(lambda: stats(peer)["mode"] == "redis")
            until(lambda: redis_command(redis_port, "ZSCORE", key, during_outage) is not None)
            print("PASS Redis write rejection falls back without changing MySQL success", flush=True)

            redis_command(redis_port, "CLIENT", "PAUSE", "1000")
            until(lambda: stats(peer)["mode"] == "mysql_fallback")
            timeout_id = support.create_notice(peer, "阶段四超时降级", datetime.now(timezone.utc) - timedelta(seconds=1))
            support.wait_status(peer, timeout_id, "succeeded")
            until(lambda: stats(peer)["mode"] == "redis")
            for notice_id in (stale, during_outage):
                assert support.exchange(peer, support.request("cancel_notice", {"notice_id": notice_id}))["ok"]
            print("PASS finite Redis timeout and later recovery", flush=True)
        support.stop_gracefully(server)
        server = None
    finally:
        terminate(server)
        terminate(redis_process)


if __name__ == "__main__":
    main()
