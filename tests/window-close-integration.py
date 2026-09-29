"""Close actual packaged QA windows and check their process handles, including stuck descendants."""
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import time
import uuid
import auth_test_support as support

user = ctypes.WinDLL("user32", use_last_error=True)
kernel = ctypes.WinDLL("kernel32", use_last_error=True)
callback_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user.EnumWindows.argtypes = [callback_type, wintypes.LPARAM]
user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user.IsWindowVisible.argtypes = [wintypes.HWND]
user.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
kernel.OpenProcess.restype = wintypes.HANDLE
kernel.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
kernel.CloseHandle.argtypes = [wintypes.HANDLE]


def wait_for(test, message, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = test()
        if value:
            return value
        time.sleep(.03)
    raise AssertionError(message)


def window_for(pid):
    result = []
    @callback_type
    def inspect(hwnd, unused):
        owner = wintypes.DWORD()
        user.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user.IsWindowVisible(hwnd):
            rect = wintypes.RECT()
            user.GetWindowRect(hwnd, ctypes.byref(rect))
            if rect.right - rect.left >= 900 and rect.bottom - rect.top >= 600:
                result.append(hwnd)
        return True
    user.EnumWindows(inspect, 0)
    return result[0] if result else None


def owned_children(pid):
    command = ("[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false); @(Get-CimInstance Win32_Process -Filter 'ParentProcessId = " + str(pid) +
               "' | Where-Object { $_.Name -eq 'gamenotify_server.exe' } | "
               "Select-Object ProcessId,ExecutablePath) | ConvertTo-Json -Compress")
    value = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command],
                           capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=8,
                           creationflags=subprocess.CREATE_NO_WINDOW)
    assert value.returncode == 0, "own-child inventory failed"
    data = json.loads(value.stdout) if value.stdout.strip() else []
    return data if isinstance(data, list) else [data]


def ready(port):
    try:
        with support.peer_at(port, authenticate=False) as peer:
            value = support.exchange_raw(peer, support.request("hello", {}))
            return value.get("ok") and value["data"].get("password_min_length") == 6
    except (OSError, AssertionError):
        return False


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    root = support.ROOT
    out = root / "out/stage5f-close"
    out.mkdir(parents=True, exist_ok=True)
    (out / "window-close-integration.json").write_text('{"passed":false}', encoding="utf-8")
    record = json.loads((root / "out/stage5d/package-local.json").read_text(encoding="utf-8-sig"))
    qa = out / ("qa-close-" + uuid.uuid4().hex[:12])
    assert qa.resolve().is_relative_to(out.resolve())
    package = qa / "local"
    shutil.copytree(record["directory"], package)
    service = package / "service/gamenotify_server.exe"
    backup = package / "service/gamenotify_server.real.exe"
    shutil.copy2(service, backup)
    fixture = support.BUILD / "gamenotify_unresponsive_service_test.exe"
    env = os.environ.copy()
    windows = os.environ["SystemRoot"]
    env["PATH"] = os.pathsep.join((str(Path(windows) / "System32"), windows))
    for key in list(env):
        if key.startswith(("GAMENOTIFY_DB_", "GAMENOTIFY_REDIS_")) or key in ("QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QML2_IMPORT_PATH", "QTDIR"):
            env.pop(key, None)
    runs = []
    scenarios = ("ready-close-old-tray-setting", "immediate-close", "starting-stuck-close",
                 "gui-crash-stuck-descendant", "server-crash-descendant", "failed-config-close")
    try:
        for mode in scenarios:
            fake = "stuck" in mode or mode == "server-crash-descendant"
            shutil.copy2(fixture if fake else backup, service)
            prefs = qa / ("prefs-" + mode)
            prefs.mkdir()
            (prefs / "appearance.ini").write_text("[runtime]\nclose_behavior=tray\n", encoding="utf-8")
            marker = service.parent / "qa-child.pid"
            marker.unlink(missing_ok=True)
            flag = service.parent / "qa-spawn-child.flag"
            if fake:
                flag.touch()
            else:
                flag.unlink(missing_ok=True)
            with socket.socket() as peer:
                peer.bind(("127.0.0.1", 0))
                port = peer.getsockname()[1]
            config = prefs / "client.json"
            config.write_text(json.dumps({"server_port": port, "start_local_service": True}), encoding="utf-8")
            settings = env.copy()
            settings["GAMENOTIFY_PREFS_DIR"] = str(prefs)
            path = prefs / "missing.json" if mode == "failed-config-close" else config
            process = subprocess.Popen([str(package / "GameNotify.exe"), "--client-config", str(path)],
                                       cwd=package, env=settings, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                       creationflags=subprocess.CREATE_NO_WINDOW)
            handles, pids = [], []
            started = time.monotonic()
            try:
                hwnd = wait_for(lambda: window_for(process.pid), "actual QA main window absent")
                if mode == "ready-close-old-tray-setting":
                    wait_for(lambda: ready(port), "real service not ready")
                if mode not in ("immediate-close", "failed-config-close"):
                    rows = wait_for(lambda: owned_children(process.pid), "owned service absent")
                    assert len(rows) == 1 and Path(rows[0]["ExecutablePath"]).resolve() == service.resolve()
                    pids.append(rows[0]["ProcessId"])
                if fake:
                    wait_for(lambda: marker.exists() and marker.read_text().isdigit(), "stuck descendant not created")
                    pids.append(int(marker.read_text()))
                for pid in pids:
                    handle = kernel.OpenProcess(0x00100001, False, pid)  # SYNCHRONIZE | PROCESS_TERMINATE, our own fixtures only.
                    assert handle and kernel.WaitForSingleObject(handle, 0) == 258, "fixture was not live"
                    handles.append(handle)
                if mode == "server-crash-descendant":
                    assert kernel.TerminateProcess(handles[0], 7), "could not terminate own fake service"
                    assert kernel.WaitForSingleObject(handles[1], 3000) == 0, "unexpected server death left descendant"
                closing_at = time.monotonic()
                if mode == "gui-crash-stuck-descendant":
                    process.kill()
                else:
                    assert user.PostMessageW(hwnd, 0x0010, 0, 0), "actual WM_CLOSE failed"
                process.wait(timeout=9)
                if mode != "gui-crash-stuck-descendant":
                    assert process.returncode == 0, "window close failed to exit normally"
                for handle in handles:
                    assert kernel.WaitForSingleObject(handle, 3000) == 0, "owned background process survived GUI exit"
                # In immediate-close mode a child can be created between observing the window and WM_CLOSE.
                assert not owned_children(process.pid), "GUI exit left a late-started service"
                if mode != "failed-config-close":
                    assert "close_behavior" not in (prefs / "appearance.ini").read_text(encoding="utf-8-sig"), "legacy tray preference retained"
                elapsed = round(time.monotonic() - closing_at, 3)
                runs.append({"mode": mode, "gui_exited": True, "owned_pids": pids, "owned_processes_exited": True,
                             "close_to_check_seconds": elapsed, "gui_exit_code": process.returncode})
                print("PASS " + mode + ": GUI and owned process tree exited", flush=True)
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=5)
                for handle in handles:
                    if kernel.WaitForSingleObject(handle, 3000) == 258:
                        kernel.TerminateProcess(handle, 9)
                        kernel.WaitForSingleObject(handle, 3000)
                    kernel.CloseHandle(handle)
    finally:
        shutil.copy2(backup, service)
        (service.parent / "qa-spawn-child.flag").unlink(missing_ok=True)
        (package / "service/config/db.json").unlink(missing_ok=True)  # Remove only this run's private credential copy.
    (out / "window-close-integration.json").write_text(json.dumps({"passed": True, "runs": runs,
        "clean_windows_path": True, "legacy_tray_preference_removed": True,
        "qa_credential_copy_removed": True, "account_or_notice_rows_modified": False}, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
