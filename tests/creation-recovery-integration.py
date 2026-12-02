"""Exercise the real Windows compose window across process and account boundaries."""
from contextlib import contextmanager
from datetime import datetime
import importlib
import secrets
import subprocess
import tempfile
import threading
import time
import uuid
from pathlib import Path

import auth_test_support as support

desktop = importlib.import_module("stage5c-desktop-integration")
server = desktop.server


@contextmanager
def proxy_at(port, **kwargs):
    with desktop.ResponseLossProxy(port, **kwargs) as proxy:
        thread = threading.Thread(target=proxy.serve_forever, daemon=True)
        thread.start()
        try:
            yield proxy
        finally:
            proxy.shutdown()
            thread.join(timeout=3)
            if proxy.commit_error:
                raise proxy.commit_error


def probe(child_env, port, action, log, terminate_after=None):
    command = [str(support.BUILD / "gamenotify_fluent_desktop_test.exe"), str(port)]
    child = {**child_env, "GAMENOTIFY_TEST_JOURNAL_ACTION": action}
    with log.open("wb") as stream:
        process = subprocess.Popen(command, cwd=support.ROOT, env=child, stdout=stream, stderr=subprocess.STDOUT,
                                   creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            if terminate_after:
                deadline = time.monotonic() + 16
                while not terminate_after.is_file() and process.poll() is None and time.monotonic() < deadline:
                    time.sleep(.05)
                assert terminate_after.is_file() and process.poll() is None, "native process exited before first commit"
                process.terminate()
                assert process.wait(timeout=8) != 0
            else:
                status = process.wait(timeout=38)
                assert status == 0, f"{action} failed with exit {status}: {log.read_text(encoding='utf-8', errors='replace')[-1600:]}"
        finally:
            server.stop(process)
    print(log.read_text(encoding="utf-8", errors="replace").strip(), flush=True)


def verify_delivery(env, notice_id, target):
    deadline = time.monotonic() + 13
    while time.monotonic() < deadline:
        messages = support.sql(env, "SELECT m.player_id,m.created_at>=n.execute_at "
                               "FROM inbox_messages m JOIN notices n ON n.id=m.notice_id WHERE n.id=" + notice_id)
        if messages:
            break
        time.sleep(.15)
    assert messages == [target + "\t1"], "the expected player must receive exactly one message at or after UTC due time"
    assert support.sql(env, "SELECT COUNT(*) FROM notice_events WHERE event_type='created' AND notice_id=" + notice_id) == ["1"]


def main():
    run_tag = uuid.uuid4().hex[:10]
    evidence = support.ROOT / "out" / "stage2-recovery" / run_tag
    evidence.mkdir(parents=True)
    env = support.environment()
    env.update(GAMENOTIFY_SCHEDULER="mysql", QT_QPA_PLATFORM="windows", QT_SCALE_FACTOR="1")
    owner = "qa_re_" + run_tag
    renamed = owner + "_new"
    other = "qa_other_" + run_tag
    player_account = "qa_rp_" + run_tag
    password, next_password, other_password, player_password = (secrets.token_urlsafe(24) for _ in range(4))
    player = str(700000000 + secrets.randbelow(100000000))
    prefix = "Qt5C-" + run_tag + "-"
    fixture_accounts = []
    player_created = False
    service = None

    def rows(tag):
        return support.sql(env, "SELECT id,request_id,execute_at FROM notices WHERE title=" +
                           support.sql_string(prefix + tag + "-journal"))

    def start_backend():
        port = server.free_port()
        return port, server.launch(env, port)

    try:
        support.sql(env, "INSERT INTO players(id,display_name) VALUES (" + player + ",'Recovery QA')")
        player_created = True
        for username, secret, role, target in ((owner, password, "admin", None), (other, other_password, "admin", None),
                                                (player_account, player_password, "player", player)):
            account = support.account_command(env, "create", username, secret, role, target)
            fixture_accounts.append(account["id"])
        port, service = start_backend()
        with tempfile.TemporaryDirectory(prefix="gn-recovery-fixture-") as location:
            folder = Path(location).resolve()

            def case(tag):
                preferences = folder / tag
                preferences.mkdir()
                child = {**env, "GAMENOTIFY_PREFS_DIR": str(preferences),
                         "GAMENOTIFY_TEST_SCREEN_DIR": str(evidence / tag),
                         "GAMENOTIFY_TEST_JOURNAL_MARKER": str(preferences / "ready"),
                         "GAMENOTIFY_TEST_TAG": run_tag + "-" + tag,
                         "GAMENOTIFY_TEST_PLAYER_ID": player,
                         "GAMENOTIFY_TEST_APP_USERNAME": owner, "GAMENOTIFY_TEST_APP_PASSWORD": password,
                         "GAMENOTIFY_TEST_RENAMED_ADMIN": renamed, "GAMENOTIFY_TEST_NEW_PASSWORD": next_password}
                return preferences, child

            for name in ("draft", "blocked"):
                preferences, child = case(name)
                if name == "blocked":
                    (preferences / "pending-notices").write_bytes(b"synthetic storage obstruction")
                probe(child, port, name, evidence / f"{name}.log")
                assert not rows(name), f"{name} still sent a request"
                assert not list(preferences.rglob("*.pending"))
            print("PASS exiting before submission and unavailable local storage created no notice", flush=True)

            for name in ("close", "terminate", "logout", "corrupt", "credentials"):
                preferences, child = case(name)
                marker = Path(child["GAMENOTIFY_TEST_JOURNAL_MARKER"])

                def observe_commit(notice_id, submission):
                    result = rows(name)
                    assert len(result) == 1 and result[0].split("\t")[:2] == [notice_id, submission[1]]
                    assert len(list(preferences.rglob("*.pending"))) == 1, "creation was sent before durable write"
                    marker.touch()

                with proxy_at(port, verify_commit=observe_commit) as proxy:
                    probe(child, proxy.server_address[1], name, evidence / f"{name}-submit.log",
                          terminate_after=marker if name == "terminate" else None)
                    assert marker.is_file() and len(proxy.creates) == 1
                    notice_id, request_id = proxy.committed_id, proxy.committed_request
                journal, = preferences.rglob("*.pending")
                encrypted = journal.read_bytes()
                assert encrypted and b"request_id" not in encrypted and (prefix + name).encode() not in encrypted
                assert all(secret.encode() not in encrypted for secret in (password, next_password))

                if name == "close":
                    alternate = {**child, "GAMENOTIFY_TEST_APP_USERNAME": other,
                                 "GAMENOTIFY_TEST_APP_PASSWORD": other_password}
                    probe(alternate, port, "invisible", evidence / "other-admin-desktop.log")
                    data = {"creation_request_id": request_id}
                    for user, secret, code in ((other, other_password, "NOT_FOUND"),
                                                (player_account, player_password, "FORBIDDEN")):
                        with support.peer_at(port, username=user, password=secret) as peer:
                            response = server.exchange(peer, "get_creation_result", data)
                            assert response["code"] == code and not response.get("data")
                    assert journal.read_bytes() == encrypted
                    server.stop(service)
                    port, service = start_backend()
                    print("PASS other admin and player cannot see recovery receipt; independent service restarted", flush=True)
                if name == "corrupt":
                    damaged = bytes([encrypted[0] ^ 1]) + encrypted[1:]
                    journal.write_bytes(damaged)
                    probe(child, port, "blocked", evidence / "corrupt-reopen.log")
                    assert journal.read_bytes() == damaged and len(rows(name)) == 1
                    verify_delivery(env, notice_id, player)
                    continue
                if name == "credentials":
                    child.update(GAMENOTIFY_TEST_APP_USERNAME=renamed, GAMENOTIFY_TEST_APP_PASSWORD=next_password)
                if name == "terminate":
                    with proxy_at(port, hold_lookup=True) as proxy:
                        probe(child, proxy.server_address[1], "lookup-timeout", evidence / "lookup-timeout.log")
                        assert not proxy.creates and not proxy.hold_lookup
                else:
                    probe(child, port, "lookup", evidence / f"{name}-lookup.log")
                assert not list(preferences.rglob("*.pending")), "confirmed recovery record was not cleared"
                assert len(rows(name)) == 1 and rows(name)[0].split("\t")[:2] == [notice_id, request_id]
                verify_delivery(env, notice_id, player)
                probe(child, port, "committed", evidence / f"{name}-confirmed-close.log")
                print(f"PASS {name} preserved creation identity, one event, one on-time-or-later receipt", flush=True)

            preferences, child = case("undelivered")
            child.update(GAMENOTIFY_TEST_APP_USERNAME=renamed, GAMENOTIFY_TEST_APP_PASSWORD=next_password)
            marker = Path(child["GAMENOTIFY_TEST_JOURNAL_MARKER"])
            with proxy_at(port, hold_request=lambda _: marker.touch()) as proxy:
                probe(child, proxy.server_address[1], "submit", evidence / "undelivered-submit.log")
                assert not rows("undelivered") and len(list(preferences.rglob("*.pending"))) == 1
                probe(child, proxy.server_address[1], "retry", evidence / "undelivered-retry.log")
                before, after = proxy.creates
                assert before[1] == after[1] and before[3] == after[3], "retry changed original ID, content or UTC"
                record, = rows("undelivered")
                notice_id, request_id, stored_time = record.split("\t")
                assert request_id == before[1] and datetime.fromisoformat(stored_time) == datetime.fromisoformat(
                    before[3]["execute_at"]).replace(tzinfo=None)
                verify_delivery(env, notice_id, player)
                assert not list(preferences.rglob("*.pending"))
            print("PASS lookup miss did not resubmit automatically; explicit retry sent identical request", flush=True)
    finally:
        server.stop(service)
        owned = support.sql(env, "SELECT id FROM notices WHERE LOCATE(" + support.sql_string(prefix) + ",title)=1")
        if owned:
            ids = ",".join(owned)
            support.sql(env, "START TRANSACTION; DELETE FROM notice_events WHERE notice_id IN (" + ids +
                "); DELETE FROM inbox_messages WHERE notice_id IN (" + ids + "); DELETE FROM notice_targets WHERE notice_id IN (" +
                ids + "); DELETE FROM notices WHERE id IN (" + ids + "); COMMIT")
        if fixture_accounts:
            support.sql(env, "DELETE FROM app_accounts WHERE id IN (" + ",".join(fixture_accounts) + ")")
        if player_created:
            support.sql(env, "DELETE FROM players WHERE id=" + player)


if __name__ == "__main__":
    main()
