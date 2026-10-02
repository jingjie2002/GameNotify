"""Real application-login fixtures. Passwords stay in memory/child environment, never logs."""
import atexit
import json
import os
import secrets
import socket
import struct
import subprocess
import tempfile
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = Path(os.environ.get("GAMENOTIFY_BUILD_DIR", ROOT / "build-ninja"))
_credentials = None
_owned_admins = []

def environment():
    config = json.loads((ROOT / "local-config/db.json").read_text(encoding="utf-8-sig"))
    env = os.environ.copy()
    for source, target in (("db_user", "USER"), ("db_password", "PASSWORD"),
                           ("db_host", "HOST"), ("db_port", "PORT"), ("db_name", "NAME")):
        env["GAMENOTIFY_DB_" + target] = str(config[source])
    env["PATH"] = os.pathsep.join((config["qt_bin"], config["mysql_lib"], env["PATH"]))
    return env

def sql_string(value):
    encoded = str(value).encode("utf-8").hex()
    return "CONVERT(0x" + encoded + " USING utf8mb4)" if encoded else "''"

def sql(env, query, check=True):
    config = json.loads((ROOT / "local-config/db.json").read_text(encoding="utf-8-sig"))
    executable = Path(config["mysql_lib"]).parent / "bin/mysql.exe"
    def option(value):
        return '"' + str(value).replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\r", "\\r") + '"'
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", prefix="gamenotify-test-", suffix=".cnf", delete=False) as source:
        config_path = Path(source.name)
        source.write("[client]\n" + "\n".join(key + "=" + option(env["GAMENOTIFY_DB_" + field])
                     for key, field in (("host", "HOST"), ("port", "PORT"), ("user", "USER"),
                                        ("password", "PASSWORD"), ("database", "NAME"))) + "\n")
    try:
        result = subprocess.run([str(executable), "--defaults-extra-file=" + str(config_path), "--default-character-set=utf8mb4",
                                 "--batch", "--raw", "--skip-column-names", "-e", query],
                                capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=20)
        if check and result.returncode:
            raise AssertionError("test SQL operation failed; exit code " + str(result.returncode))
        return result.stdout.splitlines() if check else result.returncode
    finally:
        config_path.unlink()

def account_command(env, command, username, password=None, role=None, player_id=None):
    args = [str(BUILD / "gamenotify_accounts.exe"), command, "--username", username]
    if role:
        args += ["--role", role, "--display-name", "QA application account"]
    if player_id:
        args += ["--player-id", str(player_id)]
    child = env.copy()
    if password is not None:
        child["GAMENOTIFY_ACCOUNT_PASSWORD"] = password
    result = subprocess.run(args, cwd=ROOT, env=child, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=20)
    if result.returncode:
        raise AssertionError("account fixture command failed (" + command + "); check migration/build; exit code " + str(result.returncode))
    return json.loads(result.stdout) if command == "create" else None

def prepare_admin(env):
    global _credentials
    username = env.get("GAMENOTIFY_TEST_APP_USERNAME")
    password = env.get("GAMENOTIFY_TEST_APP_PASSWORD")
    if not username or not password:
        username = "qa5b_reg_" + uuid.uuid4().hex[:16]
        password = secrets.token_urlsafe(24)
        account_command(env, "create", username, password, "admin")
        _owned_admins.append((env.copy(), username))
        env["GAMENOTIFY_TEST_APP_USERNAME"] = username
        env["GAMENOTIFY_TEST_APP_PASSWORD"] = password
    _credentials = (username, password)
    return username, password

def cleanup():
    while _owned_admins:
        env, username = _owned_admins.pop()
        try:
            sql(env, "DELETE FROM app_accounts WHERE username=" + sql_string(username))
        except Exception:
            # No secrets in the failure report. Retain the disabled/isolated QA row if DB is unavailable.
            print("NOTE: QA administrator cleanup could not finish")
atexit.register(cleanup)

def frame(value):
    payload = json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return struct.pack("!I", len(payload)) + payload

def receive(peer):
    def exact(count):
        data = bytearray()
        while len(data) < count:
            part = peer.recv(count - len(data))
            if not part:
                raise AssertionError("connection closed before response")
            data.extend(part)
        return bytes(data)
    size = struct.unpack("!I", exact(4))[0]
    assert 0 < size <= 1024 * 1024
    return json.loads(exact(size).decode("utf-8"))

def bind(peer, value):
    result = value.copy()
    result["session_token"] = peer.session_token
    return result

def exchange_raw(peer, value):
    peer.sendall(frame(value))
    result = receive(peer)
    assert result["request_id"] == value["request_id"], "request correlation failed"
    return result

def request(op, data=None):
    return {"request_id": str(uuid.uuid4()), "op": op, "data": data or {}}

def login(peer, username, password, role=None):
    data = {"username": username, "password": password}
    if role:
        data["expected_role"] = role
    result = exchange_raw(peer, request("login", data))
    if not result["ok"]:
        raise AssertionError("fixture login failed: " + result["code"])
    peer.session_token = result["data"]["session_token"]
    return result["data"]["account"]

class AuthSocket(socket.socket):
    session_token = ""

def peer_at(port, authenticate=True, username=None, password=None, role=None):
    peer = AuthSocket(socket.AF_INET, socket.SOCK_STREAM)
    peer.settimeout(15)
    peer.connect(("127.0.0.1", port))
    if authenticate:
        if username is None:
            if _credentials is None:
                peer.close()
                raise AssertionError("prepare application-login fixture first")
            username, password = _credentials
        try:
            login(peer, username, password, role)
        except Exception:
            peer.close()
            raise
    return peer
