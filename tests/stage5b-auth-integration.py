"""Real MySQL/TCP authorization checks, using isolated QA accounts and players."""
import json
import os
import re
import secrets
import socket
import subprocess
import sys
import time
import uuid
from datetime import datetime, timedelta, timezone
from pathlib import Path
import auth_test_support as support

ROOT = support.ROOT
checks = []

def passed(label):
    checks.append(label)
    print("PASS " + label, flush=True)

def expect_code(response, code):
    assert response["code"] == code, "expected " + code + ", received " + response["code"]

def exchange(peer, op, data=None):
    return support.exchange_raw(peer, support.bind(peer, support.request(op, data)))

def free_port():
    with socket.socket() as peer:
        peer.bind(("127.0.0.1", 0))
        return peer.getsockname()[1]

def launch(env, port):
    process = subprocess.Popen([str(support.BUILD / "gamenotify_server.exe"), str(port)], cwd=ROOT, env=env,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
    for _ in range(60):
        try:
            with support.peer_at(port, authenticate=False):
                return process
        except OSError:
            if process.poll() is not None:
                raise AssertionError("authorization service exited before listening")
            time.sleep(.1)
    process.terminate()
    process.wait(timeout=10)
    raise AssertionError("authorization service did not listen")

def stop(process):
    if process and process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()

def main():
    output = ROOT / "out/stage5b/auth-integration.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps({"passed": False, "checks": []}), encoding="utf-8")
    env = support.environment()
    env["GAMENOTIFY_SCHEDULER"] = "mysql"
    admin_name, admin_password = support.prepare_admin(env)
    tag = uuid.uuid4().hex[:12]
    player_base = 900000000 + secrets.randbelow(90000000)
    player_ids = [str(player_base), str(player_base + 1)]
    names = ["qa5b_p1_" + tag, "qa5b_p2_" + tag]
    bad_name = "qa5b_bad_" + tag
    passwords = [secrets.token_urlsafe(24), secrets.token_urlsafe(24)]
    notices = []
    created_players = []
    created_accounts = []
    native_request_id = None
    before_ids = set(support.sql(env, "SELECT id FROM notices"))
    server = expiry_server = unavailable_server = None
    try:
        for index, player_id in enumerate(player_ids):
            support.sql(env, "INSERT INTO players(id,display_name) VALUES (" + player_id + "," +
                        support.sql_string("QA5B " + tag + " player " + str(index)) + ")")
            created_players.append(player_id)
            support.account_command(env, "create", names[index], passwords[index], "player", player_id)
            created_accounts.append(names[index])
        hashes = support.sql(env, "SELECT password_hash FROM app_accounts WHERE username IN (" +
                             ",".join(support.sql_string(name) for name in names) + ")")
        assert len(hashes) == 2 and all(h.startswith("pbkdf2-sha256$600000$") for h in hashes)
        assert all(password not in h for password in passwords for h in hashes)
        rejected = support.sql(env, "INSERT INTO app_accounts(username,display_name,role,player_id,password_hash) VALUES (" +
                               support.sql_string(bad_name) + ",'QA','player',NULL,'invalid-test-hash')", check=False)
        if rejected == 0:
            created_accounts.append(bad_name)
        assert rejected != 0, "account role/player constraint was not enforced"
        passed("migration fields, salted password hashes and account constraints")
        port = free_port()
        server = launch(env, port)
        with support.peer_at(port, authenticate=False) as guest:
            hello = support.exchange_raw(guest, support.request("hello"))
            assert hello["ok"] and hello["data"]["authentication_required"]
            for op in ("create_notice", "cancel_notice", "get_notice", "list_notices", "list_inbox", "list_my_inbox",
                       "get_message", "list_players", "notice_stats", "run_due", "scheduler_stats", "health", "whoami"):
                expect_code(support.exchange_raw(guest, support.request(op)), "AUTH_REQUIRED")
            bad_login = support.exchange_raw(guest, support.request("login", {"username": admin_name, "password": "incorrect private fixture"}))
            expect_code(bad_login, "AUTH_FAILED")
            for _ in range(5):
                expect_code(support.exchange_raw(guest, support.request("login", {"username": "qa5b_missing_" + tag, "password": "incorrect private fixture"})), "AUTH_FAILED")
            expect_code(support.exchange_raw(guest, support.request("login", {"username": "qa5b_missing_" + tag, "password": "incorrect private fixture"})), "AUTH_RATE_LIMITED")
        passed("guest operation rejection, bad credentials and login attempt limit")
        with support.peer_at(port) as admin, support.peer_at(port, username=names[0], password=passwords[0], role="player") as player1, \
                support.peer_at(port, username=names[1], password=passwords[1], role="player") as player2:
            with support.peer_at(port, authenticate=False) as guest:
                stolen = support.request("list_notices")
                stolen["session_token"] = admin.session_token
                expect_code(support.exchange_raw(guest, stolen), "AUTH_REQUIRED")
            stolen = support.request("list_notices")
            stolen["session_token"] = admin.session_token
            expect_code(support.exchange_raw(player1, stolen), "AUTH_INVALID")
            for op in ("create_notice", "cancel_notice", "get_notice", "list_notices", "list_players", "notice_stats", "run_due", "scheduler_stats"):
                forged = support.bind(player1, support.request(op, {"role": "admin"}))
                forged["role"] = "admin"
                expect_code(support.exchange_raw(player1, forged), "FORBIDDEN")
            passed("connection-bound tokens and service-side administrator permission")
            title = "QA5B " + tag + " %_'活动通知"
            create = support.request("create_notice", {"title": title, "body": "真实定向消息验证",
                                      "execute_at": (datetime.now(timezone.utc) - timedelta(seconds=1)).isoformat(timespec="milliseconds").replace("+00:00", "Z"),
                                      "player_ids": [player_ids[0]]})
            created = support.exchange_raw(admin, support.bind(admin, create))
            assert created["ok"], "admin create failed: " + created["code"]
            notice_id = created["data"]["id"]
            notices.append(notice_id)
            deadline = time.monotonic() + 12
            while time.monotonic() < deadline:
                detail = exchange(admin, "get_notice", {"notice_id": notice_id})
                if detail["ok"] and detail["data"]["status"] == "succeeded":
                    break
                time.sleep(.15)
            else:
                raise AssertionError("real scheduled delivery did not complete")
            duplicate = support.exchange_raw(admin, support.bind(admin, create))
            assert duplicate["ok"] and duplicate["data"]["duplicate_request"] and duplicate["data"]["id"] == notice_id
            own = exchange(player1, "list_my_inbox")["data"]["messages"]
            other = exchange(player2, "list_my_inbox")["data"]["messages"]
            assert len(own) == 1 and own[0]["title"] == title and not other
            assert "notice_id" not in own[0]
            message_id = own[0]["id"]
            assert exchange(player1, "get_message", {"message_id": message_id})["data"]["body"] == "真实定向消息验证"
            expect_code(exchange(player2, "get_message", {"message_id": message_id}), "NOT_FOUND")
            expect_code(exchange(player2, "get_message", {"message_id": "18446744073709551615"}), "NOT_FOUND")
            expect_code(exchange(player1, "list_inbox", {"player_id": player_ids[1]}), "FORBIDDEN")
            expect_code(exchange(player1, "list_my_inbox", {"player_id": player_ids[1], "role": "admin"}), "FORBIDDEN")
            assert len(exchange(player1, "list_inbox", {"player_id": player_ids[0]})["data"]["messages"]) == 1
            passed("real admin create, automatic unique delivery and own-message ownership")
            filtered = exchange(admin, "list_notices", {"query": "%_'", "status": "succeeded", "limit": 1})
            assert filtered["ok"] and filtered["data"]["notices"][0]["id"] == notice_id
            expect_code(exchange(admin, "list_notices", {"status": "not-a-state"}), "INVALID_INPUT")
            players = exchange(admin, "list_players", {"query": "QA5B " + tag, "limit": 1})["data"]
            assert players["has_more"] and len(players["players"]) == 1
            older = exchange(admin, "list_players", {"query": "QA5B " + tag, "limit": 1, "before_id": players["next_before_id"]})["data"]
            assert not older["has_more"] and {players["players"][0]["id"], older["players"][0]["id"]} == set(player_ids)
            counts = exchange(admin, "notice_stats")["data"]
            assert counts["all"] == sum(counts[s] for s in ("scheduled", "executing", "succeeded", "failed", "canceled"))
            assert detail["data"]["players"][0]["id"] == player_ids[0] and detail["data"]["events"]
            assert "scheduler" in exchange(admin, "health")["data"]
            assert set(exchange(player1, "health")["data"]) == {"messages_available", "account"}
            assert "password_hash" not in exchange(player1, "whoami")["data"]["account"]
            passed("literal search, cursor players, statistics, detail events and role-specific health")
            future = exchange(admin, "create_notice", {"title": "QA5B " + tag + " cancel", "body": "取消验证",
                               "execute_at": (datetime.now(timezone.utc) + timedelta(hours=1)).isoformat(timespec="milliseconds").replace("+00:00", "Z"),
                               "player_ids": [player_ids[0]]})
            assert future["ok"]
            future_id = future["data"]["id"]
            notices.append(future_id)
            assert exchange(admin, "cancel_notice", {"notice_id": future_id})["data"]["status"] == "canceled"
            expect_code(exchange(admin, "cancel_notice", {"notice_id": future_id}), "NOT_CANCELABLE")
            assert len(exchange(player1, "list_my_inbox")["data"]["messages"]) == 1
            passed("authorized cancellation and no delivery for canceled task")
            old_token = player1.session_token
            mismatch = support.exchange_raw(player1, support.request("login", {"username": names[0], "password": passwords[0], "expected_role": "admin"}))
            expect_code(mismatch, "ROLE_MISMATCH")
            expect_code(support.exchange_raw(player1, support.bind(player1, support.request("list_my_inbox"))), "AUTH_REQUIRED")
            support.login(player1, names[0], passwords[0], "player")
            forged = support.request("list_my_inbox"); forged["session_token"] = old_token
            expect_code(support.exchange_raw(player1, forged), "AUTH_INVALID")
            assert exchange(player1, "logout")["ok"]
            expect_code(exchange(player1, "list_my_inbox"), "AUTH_REQUIRED")
            assert exchange(admin, "whoami")["ok"]
            passed("role-entry mismatch, replaced token and logout invalidation")
            support.login(player1, names[0], passwords[0], "player")
            support.account_command(env, "disable", names[0])
            expect_code(exchange(player1, "list_my_inbox"), "AUTH_INVALID")
            expect_code(support.exchange_raw(player1, support.request("login", {"username": names[0], "password": passwords[0]})), "AUTH_FAILED")
            support.account_command(env, "enable", names[0])
            support.login(player1, names[0], passwords[0], "player")
            new_password = secrets.token_urlsafe(24)
            support.account_command(env, "reset-password", names[0], new_password)
            expect_code(exchange(player1, "list_my_inbox"), "AUTH_INVALID")
            expect_code(support.exchange_raw(player1, support.request("login", {"username": names[0], "password": passwords[0]})), "AUTH_FAILED")
            passwords[0] = new_password
            support.login(player1, names[0], passwords[0], "player")
            assert exchange(player1, "list_my_inbox")["ok"]
            passed("disable, enable and password reset invalidate prior sessions")
            native_env = env.copy()
            native_request_id = str(uuid.uuid4())
            native_env.update(QT_QPA_PLATFORM="offscreen", GAMENOTIFY_TEST_PLAYER_USERNAME=names[0],
                              GAMENOTIFY_TEST_PLAYER_PASSWORD=passwords[0], GAMENOTIFY_TEST_PLAYER_ID=player_ids[0],
                              GAMENOTIFY_TEST_NOTICE_REQUEST_ID=native_request_id)
            try:
                native = subprocess.run([str(support.BUILD / "gamenotify_desktop_auth_test.exe"), str(port)], cwd=ROOT, env=native_env,
                                        capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=40)
                native_output = native.stdout
            except subprocess.TimeoutExpired as error:
                native_output = error.stdout or b""
                if isinstance(native_output, bytes): native_output = native_output.decode("utf-8", "replace")
                notices.extend(re.findall(r"CREATED_NOTICE ([1-9][0-9]*)", native_output))
                raise AssertionError("native authentication test timed out") from None
            notices.extend(re.findall(r"CREATED_NOTICE ([1-9][0-9]*)", native_output))
            assert native.returncode == 0, ("native auth test failed; exit code " + str(native.returncode) +
                                          "; progress: " + native_output.strip() + "; " + native.stderr.strip())
            assert "PASS native login controls" in native_output
            passed("real Qt login controls, admin delivery, player reading and private-data clearing")
        with support.peer_at(port, authenticate=False) as pending:
            first = support.request("login", {"username": admin_name, "password": admin_password})
            logout = support.request("logout")
            pending.sendall(support.frame(first) + support.frame(logout))
            replies = {r["request_id"]: r for r in (support.receive(pending), support.receive(pending))}
            expect_code(replies[first["request_id"]], "AUTH_INVALID")
            assert replies[logout["request_id"]]["ok"]
            expect_code(support.exchange_raw(pending, support.request("whoami")), "AUTH_REQUIRED")
            first = support.request("login", {"username": admin_name, "password": admin_password})
            second = support.request("login", {"username": names[1], "password": passwords[1]})
            pending.sendall(support.frame(first) + support.frame(second))
            replies = {r["request_id"]: r for r in (support.receive(pending), support.receive(pending))}
            expect_code(replies[first["request_id"]], "AUTH_INVALID")
            assert replies[second["request_id"]]["ok"] and replies[second["request_id"]]["data"]["account"]["role"] == "player"
        passed("logout cancels pending login and newest login owns the connection")
        expiry_env = env.copy(); expiry_env["GAMENOTIFY_SESSION_TTL_SECONDS"] = "2"
        expiry_port = free_port(); expiry_server = launch(expiry_env, expiry_port)
        with support.peer_at(expiry_port, username=names[1], password=passwords[1]) as expired:
            time.sleep(2.1)
            expect_code(exchange(expired, "list_my_inbox"), "AUTH_EXPIRED")
        stop(expiry_server); expiry_server = None
        unavailable_env = env.copy(); unavailable_env["GAMENOTIFY_DB_PORT"] = str(free_port())
        unavailable_port = free_port(); unavailable_server = launch(unavailable_env, unavailable_port)
        with support.peer_at(unavailable_port, authenticate=False) as unavailable:
            result = support.exchange_raw(unavailable, support.request("login", {"username": admin_name, "password": admin_password}))
            expect_code(result, "DATABASE_ERROR")
            assert result["message"] == "database operation failed" and "data" not in result
        stop(unavailable_server); unavailable_server = None
        passed("real expiration and database-unavailable login feedback")
        with support.peer_at(port) as previous:
            prior_token = previous.session_token
        stop(server); server = launch(env, port)
        with support.peer_at(port, authenticate=False) as restarted:
            invalid = support.request("list_notices"); invalid["session_token"] = prior_token
            expect_code(support.exchange_raw(restarted, invalid), "AUTH_REQUIRED")
        passed("server restart does not restore old session tokens")
    finally:
        stop(unavailable_server); stop(expiry_server); stop(server)
        # The process can fail after MySQL commits but before its stdout is read.
        # Recover only this run's preassigned creation UUID for cleanup.
        if native_request_id:
            notices.extend(support.sql(env, "SELECT id FROM notices WHERE request_id=" + support.sql_string(native_request_id)))
        if notices:
            ids = ",".join(notices)
            support.sql(env, "START TRANSACTION; DELETE FROM notice_events WHERE notice_id IN (" + ids +
                        "); DELETE FROM inbox_messages WHERE notice_id IN (" + ids +
                        "); DELETE FROM notice_targets WHERE notice_id IN (" + ids +
                        "); DELETE FROM notices WHERE id IN (" + ids + "); COMMIT;")
        if created_accounts:
            support.sql(env, "DELETE FROM app_accounts WHERE username IN (" + ",".join(support.sql_string(n) for n in created_accounts) + ")")
        if created_players:
            support.sql(env, "DELETE FROM players WHERE id IN (" + ",".join(created_players) + ")")
    assert before_ids.issubset(set(support.sql(env, "SELECT id FROM notices"))), "preexisting notice IDs were removed"
    passed("isolated QA data cleaned and preexisting notice IDs retained")
    output.write_text(json.dumps({"passed": True, "checks": checks, "preexisting_notices": len(before_ids)}, ensure_ascii=False, indent=2), encoding="utf-8")

if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("FAIL stage 5B authorization: " + str(error), file=sys.stderr)
        raise
