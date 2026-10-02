"""Real DB, TCP and native Qt account flows. Only this run's QA rows are removed."""
import concurrent.futures
import importlib.util
import json
import os
import secrets
import shutil
import subprocess
import sys
import threading
import time
import uuid
from datetime import datetime, timedelta, timezone
from pathlib import Path
import auth_test_support as support

sys.stdout.reconfigure(encoding="utf-8")
spec = importlib.util.spec_from_file_location("auth_server", support.ROOT / "tests/stage5b-auth-integration.py")
server = importlib.util.module_from_spec(spec)
spec.loader.exec_module(server)


def main():
    folder = support.ROOT / os.environ.get("GAMENOTIFY_TEST_EVIDENCE", "out/stage5e")
    folder.mkdir(parents=True, exist_ok=True)
    output = folder / "account-flows-integration.json"
    output.write_text(json.dumps({"passed": False}), encoding="utf-8")
    env = support.environment()
    env["GAMENOTIFY_SCHEDULER"] = "mysql"
    tag = uuid.uuid4().hex[:12]
    checks, runs = [], []
    before_notices = set(support.sql(env, "SELECT id FROM notices"))
    before_players = set(support.sql(env, "SELECT id FROM players"))
    before_accounts = set(support.sql(env, "SELECT id FROM app_accounts"))
    can_bootstrap = support.sql(env, "SELECT COUNT(*) FROM app_accounts WHERE role='admin'")[0] == "0"
    initial_password = "admin123456" if can_bootstrap else secrets.token_hex(3)
    changed_password = secrets.token_hex(3)
    native_admin = "admin" if can_bootstrap else "qa5e_native_" + tag
    renamed_admin = "qa5e_new_" + tag
    qa_admin, qa_password = "qa5e_a_" + tag, secrets.token_urlsafe(24)
    ui_player, ui_password = "qa5e_ui_" + tag, secrets.token_hex(3)
    account_names, player_ids, notices = set(), set(), set()
    process = native = None
    port = server.free_port()
    claim = folder / ("claim-" + tag + ".json")

    def passed(label):
        checks.append(label)
        print("PASS " + label, flush=True)

    def raw(op, data=None):
        with support.peer_at(port, authenticate=False) as peer:
            return support.exchange_raw(peer, support.request(op, data))

    def expect_code(response, code):
        assert response.get("code") == code, "expected " + code + ", received " + str(response.get("code"))

    def register(user, password, display="QA5E " + tag):
        result = raw("register_player", {"username": user, "display_name": display, "password": password})
        if result.get("ok"):
            account = result["data"]["account"]
            account_names.add(account["username"])
            player_ids.add(account["player_id"])
            assert account["role"] == "player" and account["player_id"] not in before_players
        return result

    def native_run(mode):
        nonlocal native
        child = env.copy()
        prefs = folder / ("prefs-" + mode + "-" + tag)
        child.update(QT_QPA_PLATFORM="windows", QT_SCALE_FACTOR="1.25" if mode == "dpi125" else "1",
                     GAMENOTIFY_PREFS_DIR=str(prefs), GAMENOTIFY_TEST_ACCOUNT_SCREENS=str(folder / "screens"),
                     GAMENOTIFY_TEST_ACCOUNT_MARKER=str(claim), GAMENOTIFY_TEST_INITIAL_PASSWORD=initial_password,
                     GAMENOTIFY_TEST_ADMIN_USERNAME=native_admin, GAMENOTIFY_TEST_RENAMED_USERNAME=renamed_admin,
                     GAMENOTIFY_TEST_CHANGED_PASSWORD=changed_password, GAMENOTIFY_TEST_REGISTER_USERNAME=ui_player,
                     GAMENOTIFY_TEST_REGISTER_PASSWORD=ui_password)
        args = [str(support.BUILD / "gamenotify_account_flows_desktop_test.exe"), str(port)]
        if mode == "admin":
            args.append("--admin")
        elif mode == "dpi125":
            args.append("--layout-only")
        claim.unlink(missing_ok=True)
        stdout_path, stderr_path = folder / (mode + ".stdout.log"), folder / (mode + ".stderr.log")
        with stdout_path.open("w", encoding="utf-8") as stdout, stderr_path.open("w", encoding="utf-8") as stderr:
            native = subprocess.Popen(args, cwd=support.ROOT, env=child, stdout=stdout, stderr=stderr,
                                      creationflags=subprocess.CREATE_NO_WINDOW)
            if mode == "player":
                deadline = time.monotonic() + 40
                while not claim.exists() and native.poll() is None and time.monotonic() < deadline:
                    time.sleep(.1)
                assert claim.exists(), "registered player did not reach real login; see player logs"
                profile = json.loads(claim.read_text(encoding="utf-8"))
                assert profile["username"] == ui_player and profile["role"] == "player"
                account_names.add(ui_player)
                player_ids.add(profile["player_id"])
                with support.peer_at(port, username=qa_admin, password=qa_password, role="admin") as admin:
                    notice = server.exchange(admin, "create_notice", {
                        "title": "QA5E-" + tag, "body": "注册玩家实际投递",
                        "execute_at": (datetime.now(timezone.utc) + timedelta(seconds=1)).isoformat(timespec="milliseconds").replace("+00:00", "Z"),
                        "player_ids": [profile["player_id"]]})
                    assert notice["ok"], "notice creation failed"
                    notices.add(notice["data"]["id"])
            native.wait(timeout=100)
        text = stdout_path.read_text(encoding="utf-8")
        print(text, end="", flush=True)
        if native.returncode and notices:
            print("QA notice status: " + "; ".join(support.sql(env, "SELECT id,status,last_error FROM notices WHERE id IN (" + ",".join(notices) + ")")), flush=True)
        assert native.returncode == 0, "native " + mode + " failed; see " + str(stderr_path)
        secrets_in_memory = (initial_password, changed_password, ui_password, qa_password)
        for file in prefs.rglob("*"):
            if file.is_file():
                content = file.read_bytes()
                assert all(value.encode() not in content for value in secrets_in_memory), "password retained in preferences"
        runs.append({"mode": mode, "exit_code": native.returncode,
                     "checks": [line[5:] for line in text.splitlines() if line.startswith("PASS ")]})

    try:
        shutil.copy2(support.ROOT / "out/stage5c/build.log", folder / "build.log")
        process = server.launch(env, port)
        expect_code(raw("account_setup"), "UNKNOWN_OP")
        expect_code(raw("initialize_admin", {"password": initial_password}), "UNKNOWN_OP")
        expect_code(raw("change_password", {"old_password": initial_password, "new_password": changed_password}), "AUTH_REQUIRED")
        expect_code(raw("change_username", {"current_password": initial_password, "new_username": renamed_admin}), "AUTH_REQUIRED")
        if not can_bootstrap:
            support.account_command(env, "create", native_admin, initial_password, "admin")
            account_names.add(native_admin)
            account_names.add(renamed_admin)
        with support.peer_at(port, username=native_admin, password=initial_password) as admin:
            original_native = server.exchange(admin, "whoami")["data"]["account"]
            assert original_native["role"] == "admin"
        native_run("admin")
        server.stop(process)
        process = server.launch(env, port)
        with support.peer_at(port, username=renamed_admin, password=changed_password) as admin:
            profile = server.exchange(admin, "whoami")["data"]["account"]
            assert profile["id"] == original_native["id"] and profile["role"] == "admin"
        if can_bootstrap:
            assert support.sql(env, "SELECT COUNT(*) FROM app_accounts WHERE username='admin'")[0] == "0", "restart recreated original admin username"
            # Restore only the newly seeded account from this run through authenticated operations.
            with support.peer_at(port, username=renamed_admin, password=changed_password) as admin:
                assert server.exchange(admin, "change_username", {"current_password": changed_password, "new_username": "admin"})["ok"]
            with support.peer_at(port, username="admin", password=changed_password) as admin:
                assert server.exchange(admin, "change_password", {"old_password": changed_password, "new_password": "admin123456"})["ok"]
            with support.peer_at(port, username="admin", password="admin123456") as admin:
                assert server.exchange(admin, "whoami")["data"]["account"]["id"] == original_native["id"]
        passed("automatic default admin, removed initialization, authenticated account settings and restart persistence")

        support.account_command(env, "create", qa_admin, qa_password, "admin")
        account_names.add(qa_admin)
        expect_code(raw("register_player", {"username": "qa5e_bad_" + tag, "display_name": "QA", "password": initial_password, "role": "admin"}), "INVALID_INPUT")
        expect_code(raw("register_player", {"username": "qa5e_bad_" + tag, "display_name": "QA", "password": initial_password, "player_id": "1001"}), "INVALID_INPUT")
        expect_code(register("admin", initial_password), "USERNAME_RESERVED")
        expect_code(register("qa5e_weak_" + tag, "short"), "INVALID_INPUT")
        passed("registration rejects role escalation, existing-player binding, admin name and weak password")

        peer_user, peer_password = "qa5e_p_" + tag, secrets.token_urlsafe(24)
        registered = register("  " + peer_user.upper() + "  ", peer_password)
        assert registered["ok"] and registered["data"]["account"]["username"] == peer_user
        player_count = support.sql(env, "SELECT COUNT(*) FROM players")[0]
        expect_code(register(peer_user, peer_password), "ACCOUNT_EXISTS")
        assert support.sql(env, "SELECT COUNT(*) FROM players")[0] == player_count, "duplicate registration left orphan player"
        with support.peer_at(port, username=peer_user, password=peer_password, role="player") as player:
            expect_code(server.exchange(player, "list_notices"), "FORBIDDEN")
            expect_code(server.exchange(player, "change_username", {"current_password": peer_password, "new_username": "qa5e_denied_" + tag}), "FORBIDDEN")
            expect_code(server.exchange(player, "list_inbox", {"player_id": "1001"}), "FORBIDDEN")
            mine = server.exchange(player, "list_my_inbox")
            assert mine["ok"] and mine["data"]["messages"] == []
        passed("registration normalization, independent player, duplicate rollback and inbox isolation")

        barrier = threading.Barrier(2)
        race_user, race_password = "qa5e_r_" + tag, secrets.token_urlsafe(24)
        def race_signup():
            barrier.wait(timeout=5)
            return register(race_user, race_password)
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            responses = list(pool.map(lambda _: race_signup(), range(2)))
        assert sorted(response["code"] for response in responses) == ["ACCOUNT_EXISTS", "OK"]
        assert support.sql(env, "SELECT COUNT(*) FROM app_accounts WHERE username=" + support.sql_string(race_user))[0] == "1"
        parallel_names = ["qa5e_n1_" + tag, "qa5e_n2_" + tag]
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            responses = list(pool.map(lambda name: register(name, race_password), parallel_names))
        assert all(response["ok"] for response in responses)
        assert len({response["data"]["account"]["player_id"] for response in responses}) == 2
        passed("concurrent duplicate registration creates one account and concurrent players get unique IDs")

        rename_user, rename_target, rename_password = "qa5e_rename_" + tag, "qa5e_changed_" + tag, secrets.token_urlsafe(24)
        support.account_command(env, "create", rename_user, rename_password, "admin")
        account_names.update((rename_user, rename_target))
        with support.peer_at(port, username=rename_user, password=rename_password) as admin, support.peer_at(port, username=rename_user, password=rename_password) as old_session:
            identity = server.exchange(admin, "whoami")["data"]["account"]["id"]
            expect_code(server.exchange(admin, "change_username", {"current_password": "incorrect", "new_username": rename_target}), "OLD_PASSWORD_INCORRECT")
            expect_code(server.exchange(admin, "change_username", {"current_password": rename_password, "new_username": peer_user}), "ACCOUNT_EXISTS")
            expect_code(server.exchange(admin, "change_username", {"current_password": rename_password, "new_username": rename_user}), "USERNAME_UNCHANGED")
            expect_code(server.exchange(admin, "change_username", {"current_password": rename_password, "new_username": rename_target, "account_id": "1"}), "INVALID_INPUT")
            assert server.exchange(admin, "whoami")["data"]["account"]["username"] == rename_user
            assert server.exchange(admin, "change_username", {"current_password": rename_password, "new_username": "  " + rename_target.upper() + "  "})["ok"]
            expect_code(server.exchange(admin, "whoami"), "AUTH_INVALID")
            expect_code(server.exchange(old_session, "whoami"), "AUTH_INVALID")
        expect_code(raw("login", {"username": rename_user, "password": rename_password}), "AUTH_FAILED")
        with support.peer_at(port, username=rename_target, password=rename_password) as admin:
            profile = server.exchange(admin, "whoami")["data"]["account"]
            assert profile["id"] == identity and profile["role"] == "admin"
        child = env.copy()
        child["GAMENOTIFY_ACCOUNT_PASSWORD"] = secrets.token_urlsafe(24)
        denied = subprocess.run([str(support.BUILD / "gamenotify_accounts.exe"), "reset-password", "--username", rename_target], env=child, capture_output=True, text=True, timeout=20)
        assert denied.returncode == 1 and "FORBIDDEN" in denied.stderr
        with support.peer_at(port, username=rename_target, password=rename_password) as admin:
            assert server.exchange(admin, "whoami")["ok"]
        passed("admin rename verifies password, preserves identity, rejects collisions and players, invalidates old sessions; CLI reset blocked")

        with support.peer_at(port, username=qa_admin, password=qa_password, role="admin") as admin, support.peer_at(port, username=qa_admin, password=qa_password, role="admin") as old_session:
            next_password = secrets.token_urlsafe(24)
            expect_code(server.exchange(admin, "change_password", {"old_password": "wrong-current-password", "new_password": next_password}), "OLD_PASSWORD_INCORRECT")
            expect_code(server.exchange(admin, "change_password", {"old_password": qa_password, "new_password": "short"}), "INVALID_INPUT")
            expect_code(server.exchange(admin, "change_password", {"old_password": qa_password, "new_password": qa_password}), "PASSWORD_UNCHANGED")
            expect_code(server.exchange(admin, "change_password", {"old_password": qa_password, "new_password": next_password, "username": peer_user}), "INVALID_INPUT")
            assert server.exchange(admin, "change_password", {"old_password": qa_password, "new_password": next_password})["ok"]
            expect_code(server.exchange(admin, "whoami"), "AUTH_INVALID")
            expect_code(server.exchange(old_session, "whoami"), "AUTH_INVALID")
        with support.peer_at(port, authenticate=False) as peer:
            expect_code(support.exchange_raw(peer, support.request("login", {"username": qa_admin, "password": qa_password})), "AUTH_FAILED")
        with support.peer_at(port, username=qa_admin, password=next_password, role="admin") as admin:
            assert server.exchange(admin, "whoami")["ok"]
        passed("old password required, confirmation policy, new login and all old account sessions invalidated")

        barrier = threading.Barrier(2)
        concurrent_password = secrets.token_urlsafe(24)
        first = support.peer_at(port, username=qa_admin, password=next_password, role="admin")
        second = support.peer_at(port, username=qa_admin, password=next_password, role="admin")
        def race_change(peer):
            barrier.wait(timeout=5)
            return server.exchange(peer, "change_password", {"old_password": next_password, "new_password": concurrent_password})
        try:
            with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
                responses = list(pool.map(race_change, (first, second)))
            assert sorted(response["code"] for response in responses) == ["AUTH_INVALID", "OK"]
        finally:
            first.close(); second.close()
        with support.peer_at(port, username=qa_admin, password=concurrent_password, role="admin") as admin:
            expect_code(server.exchange(admin, "change_password", {"old_password": concurrent_password, "new_password": secrets.token_urlsafe(24)}), "ACCOUNT_RATE_LIMITED")
        passed("concurrent password changes cannot overwrite each other and account action throttling applies")
        # Continue with the authenticated new password; no administrator reset path.
        qa_password = concurrent_password
        native_run("player")
        native_run("dpi125")
        passed("native registration, admin account/password settings and minimum-size DPI verified; no private password in preferences")
    finally:
        server.stop(native)
        # If native failed after signup, discover only this run's unique username, never unrelated rows.
        for username in (ui_player,):
            for row in support.sql(env, "SELECT player_id FROM app_accounts WHERE username=" + support.sql_string(username)):
                account_names.add(username); player_ids.add(row)
        server.stop(process)
        if notices:
            ids = ",".join(notices)
            support.sql(env, "START TRANSACTION; DELETE FROM notice_events WHERE notice_id IN ("+ids+"); DELETE FROM inbox_messages WHERE notice_id IN ("+ids+"); DELETE FROM notice_targets WHERE notice_id IN ("+ids+"); DELETE FROM notices WHERE id IN ("+ids+"); COMMIT;")
        if account_names:
            support.sql(env, "DELETE FROM app_accounts WHERE username IN (" + ",".join(support.sql_string(name) for name in account_names) + ")")
        if player_ids:
            support.sql(env, "DELETE FROM players WHERE id IN (" + ",".join(player_ids) + ")")
        claim.unlink(missing_ok=True)
    assert before_notices.issubset(set(support.sql(env, "SELECT id FROM notices"))), "existing notices removed"
    assert before_players.issubset(set(support.sql(env, "SELECT id FROM players"))), "existing players removed"
    assert before_accounts.issubset(set(support.sql(env, "SELECT id FROM app_accounts"))), "existing accounts removed"
    passed("owned QA accounts, players and notices cleaned; all preexisting IDs preserved")
    output.write_text(json.dumps({"passed": True, "checks": checks, "runs": runs,
        "default_admin_created": can_bootstrap, "admin_settings_native_verified": True, "preexisting_notices": len(before_notices),
        "preexisting_players": len(before_players), "preexisting_accounts": len(before_accounts),
        "qa_data_cleaned": True, "screens": sorted(path.name for path in (folder / "screens").glob("*.png"))}, ensure_ascii=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
