"""Native Windows Ela/Qt controls with isolated MySQL accounts and player fixtures."""
import importlib.util
import json
import os
import re
import secrets
import socket
import socketserver
import struct
import subprocess
import sys
import time
import threading
import uuid
from datetime import datetime, timedelta, timezone
from pathlib import Path
import auth_test_support as support

spec = importlib.util.spec_from_file_location("stage5b", support.ROOT / "tests/stage5b-auth-integration.py")
server = importlib.util.module_from_spec(spec)
spec.loader.exec_module(server)
redis_spec = importlib.util.spec_from_file_location("stage4", support.ROOT / "tests/stage4-redis-integration.py")
redis_support = importlib.util.module_from_spec(redis_spec)
redis_spec.loader.exec_module(redis_support)

class ResponseLossProxy(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    def __init__(self, port, verify_commit=None, *, hold_request=None, hold_lookup=False):
        self.backend_port = port
        self.committed_id = None
        self.committed_request = None
        self.lock = threading.Lock()
        self.verify_commit = verify_commit
        self.hold_request = hold_request
        self.hold_lookup = hold_lookup
        self.commit_error = None
        self.creates = []
        super().__init__(("127.0.0.1",0),ResponseLossHandler)
    def handle_error(self,request,address):
        # Expected EOF/shutdown is part of this fixture; no frame contents are logged.
        pass

class ResponseLossHandler(socketserver.BaseRequestHandler):
    def handle(self):
        def read(peer):
            def exact(size):
                data=bytearray()
                while len(data)<size:
                    part=peer.recv(size-len(data))
                    if not part:raise EOFError
                    data.extend(part)
                return bytes(data)
            header=exact(4);size=struct.unpack("!I",header)[0]
            if not 0<size<=1024*1024:raise EOFError
            payload=exact(size)
            return header+payload,json.loads(payload.decode("utf-8"))
        backend=socket.create_connection(("127.0.0.1",self.server.backend_port),timeout=20)
        operations={}
        def forward():
            try:
                while True:
                    raw,value=read(self.request)
                    operations[value.get("request_id")]=value.get("op")
                    if value.get("op") == "create_notice":
                        submission = (self.client_address, value["request_id"], value["client_generation"], value["data"])
                        with self.server.lock:
                            first = not self.server.creates
                            self.server.creates.append(submission)
                        if first and self.server.hold_request:
                            self.server.hold_request(submission)
                            continue
                    backend.sendall(raw)
            except (OSError,EOFError,ValueError):
                try:backend.shutdown(socket.SHUT_RDWR)
                except OSError:pass
        worker=threading.Thread(target=forward,daemon=True);worker.start()
        try:
            while True:
                raw,value=read(backend)
                with self.server.lock:
                    op = operations.pop(value.get("request_id"), None)
                    if op == "get_creation_result" and self.server.hold_lookup:
                        self.server.hold_lookup = False
                        continue
                    drop = (op == "create_notice" and value.get("ok") and self.server.committed_id is None
                            and self.server.hold_request is None)
                    if drop:
                        self.server.committed_id=value["data"]["id"]
                        self.server.committed_request=value["request_id"]
                if drop:
                    if self.server.verify_commit is not None:
                        try:
                            self.server.verify_commit(self.server.committed_id, self.server.creates[0])
                        except Exception as error:
                            self.server.commit_error = error
                        continue
                    self.request.shutdown(socket.SHUT_RDWR)
                    break
                self.request.sendall(raw)
        except (OSError,EOFError,ValueError):pass
        finally:
            backend.close();worker.join(timeout=1)

def expiry_retry(env, child, folder, tag, target):
    def verify_commit(notice_id, first):
        _, request_id, _, data = first
        row = support.sql(env, "SELECT id,request_id,title,body,execute_at,request_hash FROM notices WHERE id=" + notice_id)
        assert len(row) == 1, "first acknowledgement preceded the visible commit"
        row_id, row_request, title, body, utc, payload_hash = row[0].split("\t")
        expected_utc = datetime.fromisoformat(data["execute_at"].replace("Z", "+00:00")).replace(tzinfo=None)
        assert (row_id, row_request, title, body) == (notice_id, request_id, data["title"], data["body"])
        assert datetime.fromisoformat(utc) == expected_utc and re.fullmatch(r"[0-9a-f]{64}", payload_hash)
        assert support.sql(env, "SELECT player_id FROM notice_targets WHERE notice_id=" + notice_id) == [target]
        committed.update({"id": notice_id, "hash": payload_hash, "request_id": request_id, "execute_at": data["execute_at"]})
        print("PASS independent SQL sees first commit, original ID, UTC, content and intended target before retry", flush=True)

    committed = {}
    port = server.free_port()
    service = server.launch({**env, "GAMENOTIFY_SESSION_TTL_SECONDS": "7"}, port)
    try:
        with ResponseLossProxy(port, verify_commit) as proxy:
            thread = threading.Thread(target=proxy.serve_forever, daemon=True)
            thread.start()
            try:
                result = subprocess.run([str(support.BUILD / "gamenotify_fluent_desktop_test.exe"),
                                         str(proxy.server_address[1]), "--expiry-retry"],
                                        cwd=support.ROOT, env=child, capture_output=True, text=True,
                                        encoding="utf-8", errors="replace", timeout=55,
                                        creationflags=subprocess.CREATE_NO_WINDOW)
                (folder / "expiry.stdout.log").write_text(result.stdout, encoding="utf-8")
                (folder / "expiry.stderr.log").write_text(result.stderr, encoding="utf-8")
                print(result.stdout, flush=True)
                if proxy.commit_error is not None:
                    raise proxy.commit_error
                assert committed, "fixture failed to observe a committed create"
                assert result.returncode == 0, "native same-TCP expiry recovery failed: " + result.stderr[-1400:]
                assert len(proxy.creates) == 2, "expected one submitted request and one retry"
                first, second = proxy.creates
                assert first[:2] == second[:2] and first[2] != second[2] and first[3] == second[3], (
                    "retry did not reuse TCP, request ID, recipients, contents and UTC across login generation")
            finally:
                proxy.shutdown()
                thread.join(timeout=3)
        notice_id = committed["id"]
        deadline = time.monotonic() + 15
        messages = []
        while time.monotonic() < deadline:
            messages = support.sql(env, "SELECT player_id FROM inbox_messages WHERE notice_id=" + notice_id)
            if messages:
                break
            time.sleep(.2)
        assert messages == [target], "expected one and only one delivery to the intended player"
        by_title = support.sql(env, "SELECT id,request_hash,status FROM notices WHERE title=" +
                              support.sql_string("Qt5C-" + tag + "-expiry"))
        assert by_title == ["\t".join((notice_id, committed["hash"], "succeeded"))]
        assert support.sql(env, "SELECT COUNT(*) FROM notice_events WHERE event_type='created' AND notice_id=" + notice_id) == ["1"]
        print("PASS healthy TCP and new generation reused original ID; one notice, creation event and target delivery", flush=True)
        return {"mode": "same_tcp_expiry", "exit_code": result.returncode, "same_tcp": True,
                "notice": committed, "inbox_rows": len(messages)}
    finally:
        server.stop(service)


def main():
    expiry_only = "--expiry-only" in sys.argv[1:]
    folder = support.ROOT / "out/stage5c"
    folder.mkdir(parents=True, exist_ok=True)
    output = folder / "desktop-integration.json"
    output.write_text(json.dumps({"passed": False}), encoding="utf-8")
    env = support.environment()
    env["GAMENOTIFY_SCHEDULER"] = "mysql"
    support.prepare_admin(env)
    tag = uuid.uuid4().hex[:12]
    base = 900000000 + secrets.randbelow(80000000)
    players = [str(base + i) for i in range(60)]
    accounts = ["qa5c_p1_" + tag, "qa5c_p2_" + tag]
    passwords = [secrets.token_urlsafe(24), secrets.token_urlsafe(24)]
    notices, owned_players, owned_accounts = [], [], []
    before_ids = set(support.sql(env,"SELECT id FROM notices"))
    process = redis = native = None
    try:
        for i, player in enumerate(players):
            support.sql(env,"INSERT INTO players(id,display_name) VALUES ("+player+","+support.sql_string("QA5C " + tag + " 玩家 " + str(i))+ ")")
            owned_players.append(player)
        for i in range(2):
            support.account_command(env,"create",accounts[i],passwords[i],"player",players[i])
            owned_accounts.append(accounts[i])
        port = server.free_port()
        process = server.launch(env,port)
        with support.peer_at(port) as admin:
            for i in range(1 if expiry_only else 31):
                request = support.bind(admin,support.request("create_notice",{
                    "title":"QA5C-"+tag+"-"+str(i),"body":"原生桌面查询与分页验收",
                    "execute_at":(datetime.now(timezone.utc)+timedelta(hours=4)).isoformat(timespec="milliseconds").replace("+00:00","Z"),
                    "player_ids":[players[0]]}))
                result = support.exchange_raw(admin,request)
                assert result["ok"],"fixture creation failed: "+result["code"]
                notices.append(result["data"]["id"])
        child = env.copy()
        child.update(QT_QPA_PLATFORM="windows",GAMENOTIFY_TEST_TAG=tag,GAMENOTIFY_TEST_PLAYER_ID=players[0],
                     GAMENOTIFY_TEST_PLAYER_USERNAME=accounts[0],GAMENOTIFY_TEST_PLAYER_PASSWORD=passwords[0],
                     GAMENOTIFY_TEST_OTHER_USERNAME=accounts[1],GAMENOTIFY_TEST_OTHER_PASSWORD=passwords[1],
                     GAMENOTIFY_TEST_BAD_PORT=str(server.free_port()),GAMENOTIFY_PREFS_DIR=str(folder / ("qa-prefs-"+tag)),
                     GAMENOTIFY_TEST_SCREEN_DIR=str(folder / "screens"))
        if expiry_only:
            runs = [expiry_retry(env, child, folder, tag, players[0])]
            output.write_text(json.dumps({"passed": True, "runs": runs}, indent=2), encoding="utf-8")
            return
        runs = []
        for mode, scale in (("flow", "1"), ("dpi125", "1.25"), ("dpi150", "1.5"),
                            ("dpi200", "2"), ("materials", "1")):
            args = [str(support.BUILD / "gamenotify_fluent_desktop_test.exe"),str(port)]
            probe_env = {**child, "QT_SCALE_FACTOR": scale}
            if mode.startswith("dpi"):
                args.append("--layout-only")
                probe_env["GAMENOTIFY_PREFS_DIR"] = str(folder / f"{mode}-prefs-{tag}")
                if mode != "dpi125":
                    probe_env["GAMENOTIFY_TEST_SCREEN_DIR"] = str(folder / "screens" / mode)
            elif mode == "materials":
                args.append("--materials-only")
            result = subprocess.run(args,cwd=support.ROOT,env=probe_env,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=220,creationflags=subprocess.CREATE_NO_WINDOW)
            (folder/(mode+".stdout.log")).write_text(result.stdout,encoding="utf-8")
            (folder/(mode+".stderr.log")).write_text(result.stderr,encoding="utf-8")
            print(result.stdout,flush=True)
            assert result.returncode==0,"native "+mode+" failed; exit "+str(result.returncode)+"; "+result.stderr[-2000:]
            runs.append({"mode":mode,"exit_code":result.returncode,"checks":[line[5:] for line in result.stdout.splitlines() if line.startswith("PASS ")]})
        rows = support.sql(env,"SELECT n.id,n.status,COUNT(m.id) FROM notices n LEFT JOIN inbox_messages m ON m.notice_id=n.id WHERE n.title IN ("+
                           support.sql_string("Qt5C-"+tag+"-immediate")+","+support.sql_string("Qt5C-"+tag+"-future")+") GROUP BY n.id,n.status")
        assert len(rows)==2 and sorted((row.split("\t")[1],row.split("\t")[2]) for row in rows)==[("canceled","0"),("succeeded","1")],"native writes/double-click/terminal state not confirmed in MySQL"
        print("PASS MySQL confirms one immediate notice/message and one canceled notice",flush=True)
        with ResponseLossProxy(port) as proxy:
            thread=threading.Thread(target=proxy.serve_forever,daemon=True);thread.start()
            try:
                result=subprocess.run([str(support.BUILD/"gamenotify_fluent_desktop_test.exe"),str(proxy.server_address[1]),"--retry-only"],cwd=support.ROOT,env=child,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=70,creationflags=subprocess.CREATE_NO_WINDOW)
                (folder/"retry.stdout.log").write_text(result.stdout,encoding="utf-8");(folder/"retry.stderr.log").write_text(result.stderr,encoding="utf-8");print(result.stdout,flush=True)
                assert result.returncode==0,"native response-loss recovery failed; "+result.stderr[-1000:]
                rows=support.sql(env,"SELECT id,request_id FROM notices WHERE title="+support.sql_string("Qt5C-"+tag+"-retry"))
                assert len(rows)==1 and rows[0].split("\t")==[proxy.committed_id,proxy.committed_request],"retry created another notice or lost frozen ID"
                runs.append({"mode":"committed_response_loss","exit_code":result.returncode,"checks":[line[5:] for line in result.stdout.splitlines() if line.startswith("PASS ")]})
            finally:proxy.shutdown();thread.join(timeout=3)
        runs.append(expiry_retry(env, child, folder, tag, players[0]))
        preferences=(Path(child["GAMENOTIFY_PREFS_DIR"])/"appearance.ini").read_text(encoding="utf-8")
        assert all(secret not in preferences for secret in passwords+[env["GAMENOTIFY_TEST_APP_PASSWORD"]]) and "session_token" not in preferences,"appearance file contains login secrets"
        server.stop(process);process=None
        redis_port=server.free_port();redis=redis_support.start_redis(redis_port)
        redis_env=env.copy();redis_env.update(GAMENOTIFY_SCHEDULER="redis",GAMENOTIFY_REDIS_HOST="127.0.0.1",GAMENOTIFY_REDIS_PORT=str(redis_port),GAMENOTIFY_REDIS_KEY="gamenotify:qa5c:"+tag,GAMENOTIFY_REDIS_PASSWORD="",GAMENOTIFY_REDIS_DB="0",GAMENOTIFY_SCHEDULER_TICK_MS="100",GAMENOTIFY_SYNC_INTERVAL_MS="400",GAMENOTIFY_REDIS_RETRY_MS="300",GAMENOTIFY_REDIS_TIMEOUT_MS="200")
        port=server.free_port();process=server.launch(redis_env,port)
        marker=folder/("redis-stop-"+tag+".signal");child["GAMENOTIFY_TEST_REDIS_STOP_FILE"]=str(marker)
        with (folder/"fallback.stdout.log").open("w",encoding="utf-8") as stdout,(folder/"fallback.stderr.log").open("w",encoding="utf-8") as stderr:
            native=subprocess.Popen([str(support.BUILD/"gamenotify_fluent_desktop_test.exe"),str(port),"--fallback-only"],cwd=support.ROOT,env=child,stdout=stdout,stderr=stderr,creationflags=subprocess.CREATE_NO_WINDOW)
            deadline=time.monotonic()+25
            while not marker.exists() and native.poll() is None and time.monotonic()<deadline:time.sleep(.1)
            assert marker.exists(),"native Redis healthy stage did not complete"
            server.stop(redis);redis=None
            native.wait(timeout=65)
            assert native.returncode==0,"native Redis fallback failed; see fallback logs"
        text=(folder/"fallback.stdout.log").read_text(encoding="utf-8");print(text,flush=True)
        runs.append({"mode":"redis_outage","exit_code":native.returncode,"checks":[line[5:] for line in text.splitlines() if line.startswith("PASS ")]})
        with support.peer_at(port) as admin:
            health=server.exchange(admin,"health")
            assert health["ok"] and health["data"]["scheduler"]["mode"]=="mysql_fallback" and int(health["data"]["scheduler"]["delivered"])>=1,"fallback server did not record delivery"
        marker.unlink()
    finally:
        server.stop(native);server.stop(process);server.stop(redis)
        # This random title namespace is created by this run and never reuses existing titles.
        notices += support.sql(env,"SELECT id FROM notices WHERE title IN ("+",".join(support.sql_string("Qt5C-"+tag+"-"+name) for name in ("immediate","future","fallback","retry","expiry"))+")")
        if notices:
            ids=",".join(set(notices))
            support.sql(env,"START TRANSACTION; DELETE FROM notice_events WHERE notice_id IN ("+ids+"); DELETE FROM inbox_messages WHERE notice_id IN ("+ids+"); DELETE FROM notice_targets WHERE notice_id IN ("+ids+"); DELETE FROM notices WHERE id IN ("+ids+"); COMMIT;")
        if owned_accounts:support.sql(env,"DELETE FROM app_accounts WHERE username IN ("+",".join(support.sql_string(name) for name in owned_accounts)+")")
        if owned_players:support.sql(env,"DELETE FROM players WHERE id IN ("+",".join(owned_players)+")")
    assert before_ids.issubset(set(support.sql(env,"SELECT id FROM notices"))),"existing notices removed"
    print("PASS native QA data cleaned; existing notice IDs retained",flush=True)
    output.write_text(json.dumps({"passed":True,"runs":runs,"preexisting_notices":len(before_ids),"qa_data_cleaned":True,"no_credentials_in_preferences":True,"screens":sorted(path.name for path in (folder/"screens").glob("*.png") if re.match(r"^(\d\d-|dpi-|redis-|system-|retry-)",path.name))},ensure_ascii=False,indent=2),encoding="utf-8")

if __name__=="__main__":main()
