"""A repeatable local comparison; writes measurements, never assumes Redis wins."""

import ctypes
from ctypes import wintypes
import importlib.util
import json
import os
import statistics
import time
import uuid
from datetime import datetime, timedelta, timezone

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("stage4", ROOT / "tests/stage4-redis-integration.py")
integration = importlib.util.module_from_spec(spec)
spec.loader.exec_module(integration)
support = integration.support


class MemoryCounters(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("faults", wintypes.DWORD),
                ("peak_rss", ctypes.c_size_t), ("rss", ctypes.c_size_t),
                ("peak_pool", ctypes.c_size_t), ("pool", ctypes.c_size_t),
                ("peak_nonpaged", ctypes.c_size_t), ("nonpaged", ctypes.c_size_t),
                ("pagefile", ctypes.c_size_t), ("peak_pagefile", ctypes.c_size_t)]


kernel = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)
kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
kernel.OpenProcess.restype = wintypes.HANDLE
kernel.CloseHandle.argtypes = [wintypes.HANDLE]
kernel.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4
psapi.GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.POINTER(MemoryCounters), wintypes.DWORD]


def resources(pid):
    handle = kernel.OpenProcess(0x410, False, pid)
    if not handle:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        created, ended, system, user = (wintypes.FILETIME() for _ in range(4))
        if not kernel.GetProcessTimes(handle, ctypes.byref(created), ctypes.byref(ended),
                                      ctypes.byref(system), ctypes.byref(user)):
            raise ctypes.WinError(ctypes.get_last_error())
        memory = MemoryCounters()
        memory.cb = ctypes.sizeof(memory)
        if not psapi.GetProcessMemoryInfo(handle, ctypes.byref(memory), memory.cb):
            raise ctypes.WinError(ctypes.get_last_error())
        ticks = lambda value: (value.dwHighDateTime << 32) | value.dwLowDateTime
        return (ticks(system) + ticks(user)) / 10_000_000, memory.rss / 1024**2
    finally:
        kernel.CloseHandle(handle)


def run(mode, ordinal):
    env = integration.environment()
    redis_port, server_port = integration.free_port(), integration.free_port()
    env.update(GAMENOTIFY_SCHEDULER=mode, GAMENOTIFY_REDIS_PORT=str(redis_port),
               GAMENOTIFY_REDIS_KEY="gamenotify:bench:" + str(uuid.uuid4()),
               GAMENOTIFY_REDIS_PASSWORD="", GAMENOTIFY_REDIS_DB="0",
               GAMENOTIFY_SCHEDULER_TICK_MS="100", GAMENOTIFY_SYNC_INTERVAL_MS="1000")
    redis_process = server = None
    try:
        if mode == "redis":
            redis_process = integration.start_redis(redis_port)
        server = support.launch(server_port, env)
        with support.peer_at(server_port) as peer:
            when = datetime.now(timezone.utc) + timedelta(seconds=5)
            future = []
            for index in range(80):
                future.append(support.create_notice(
                    peer, f"性能未来任务 {ordinal}-{index}", when + timedelta(days=1)
                ))
            due = set()
            for index in range(20):
                due.add(support.create_notice(peer, f"性能到期任务 {ordinal}-{index}", when))
            integration.until(lambda: integration.stats(peer)["mode"] == mode)
            assert datetime.now(timezone.utc) < when, "seeding completed after due time; retry on an idle machine"
            before = integration.stats(peer)
            pids = [server.pid] + ([redis_process.pid] if redis_process else [])
            cpu_before = sum(resources(pid)[0] for pid in pids)
            peak_rss = 0
            started = time.monotonic()
            received = {}
            while time.monotonic() - started < 10:
                result = support.exchange(peer, support.request("list_inbox", {"player_id": "1001", "limit": 100}))
                assert result["ok"], result
                for message in result["data"]["messages"]:
                    if message["notice_id"] in due:
                        delivered_at = datetime.fromisoformat(message["created_at_utc"].replace("Z", "+00:00"))
                        received[message["notice_id"]] = (delivered_at - when).total_seconds() * 1000
                peak_rss = max(peak_rss, sum(resources(pid)[1] for pid in pids))
                time.sleep(0.2)
            elapsed = time.monotonic() - started
            after = integration.stats(peer)
            cpu = sum(resources(pid)[0] for pid in pids) - cpu_before
            assert len(received) == 20, (mode, received)
            values = sorted(received.values())
            record = {
                "mode": mode, "run": ordinal, "elapsed_s": round(elapsed, 3),
                "latency_median_ms": round(statistics.median(values), 3),
                "latency_p95_ms": round(values[18], 3),
                "mysql_statements": int(after["mysql_statements"]) - int(before["mysql_statements"]),
                "redis_commands": int(after["redis_commands"]) - int(before["redis_commands"]),
                "cpu_s_server_plus_redis": round(cpu, 4),
                "rss_peak_mib_server_plus_redis": round(peak_rss, 3),
            }
            for notice_id in future:
                result = support.exchange(peer, support.request("cancel_notice", {"notice_id": notice_id}))
                assert result["ok"], result
            print(json.dumps(record, ensure_ascii=False), flush=True)
        support.stop_gracefully(server)
        server = None
        return record
    finally:
        integration.terminate(server)
        integration.terminate(redis_process)


def main():
    records = []
    for ordinal in range(1, 4):
        for mode in ("mysql", "redis"):
            records.append(run(mode, ordinal))
    output = {
        "measured_at_utc": datetime.now(timezone.utc).isoformat(),
        "build_dir": os.environ.get("GAMENOTIFY_BUILD_DIR", "build-ninja"),
        "configuration": {"tick_ms": 100, "sync_interval_ms": 1000,
                          "future_notices": 80, "due_notices": 20,
                          "due_seconds_after_seed_start": 5,
                          "measurement_seconds": 10, "repeats": 3},
        "notes": ["MySQL statement counts cover the scheduler thread including session setup and transactions.",
                  "CPU and RSS cover the service plus private Redis, excluding the shared MySQL service.",
                  "Latency uses inbox insertion timestamps; local small workload, no production claim."],
        "records": records,
    }
    destination = ROOT / "docs/STAGE-4-BENCHMARK.json"
    destination.write_text(json.dumps(output, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Saved {destination}", flush=True)


if __name__ == "__main__":
    main()
