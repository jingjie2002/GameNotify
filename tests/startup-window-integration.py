"""Observe native show events from a freshly launched product process only."""
import ctypes
from ctypes import wintypes
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import socket
import tempfile
import time

user = ctypes.WinDLL('user32', use_last_error=True)
callback_type = ctypes.WINFUNCTYPE(None, wintypes.HANDLE, wintypes.DWORD, wintypes.HWND,
    wintypes.LONG, wintypes.LONG, wintypes.DWORD, wintypes.DWORD)
user.SetWinEventHook.argtypes = [wintypes.DWORD,wintypes.DWORD,wintypes.HMODULE,callback_type,
    wintypes.DWORD,wintypes.DWORD,wintypes.DWORD]
user.SetWinEventHook.restype = wintypes.HANDLE
user.UnhookWinEvent.argtypes = [wintypes.HANDLE]
user.GetClassNameW.argtypes = [wintypes.HWND,wintypes.LPWSTR,ctypes.c_int]
user.GetWindowRect.argtypes = [wintypes.HWND,ctypes.POINTER(wintypes.RECT)]
user.PeekMessageW.argtypes = [ctypes.POINTER(wintypes.MSG),wintypes.HWND,wintypes.UINT,wintypes.UINT,wintypes.UINT]
user.DispatchMessageW.argtypes = [ctypes.POINTER(wintypes.MSG)]
user.DispatchMessageW.restype = ctypes.c_ssize_t

def trace(exe, environment, args, expected=None):
    shows = []
    @callback_type
    def record(hook,event,hwnd,object_id,child_id,event_thread,event_time):
        if object_id != 0 or child_id != 0: return
        name = ctypes.create_unicode_buffer(256)
        user.GetClassNameW(hwnd,name,len(name))
        rect = wintypes.RECT()
        user.GetWindowRect(hwnd,ctypes.byref(rect))
        shows.append({'class':name.value,'width':rect.right-rect.left,'height':rect.bottom-rect.top})
    process = subprocess.Popen([str(exe),*args],cwd=exe.parent,env=environment,
        stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,creationflags=subprocess.CREATE_NO_WINDOW)
    hook = user.SetWinEventHook(0x8002,0x8002,None,record,process.pid,0,0)
    try:
        assert hook, 'Native window observation unavailable'
        deadline = time.monotonic()+20
        message = wintypes.MSG()
        finished = None
        while time.monotonic()<deadline:
            while user.PeekMessageW(ctypes.byref(message),None,0,0,1):
                user.DispatchMessageW(ctypes.byref(message))
            if process.poll() is not None:
                if finished is None: finished = time.monotonic()
                if time.monotonic()-finished>.2: break
            time.sleep(.001)
        assert process.poll()==0, 'Product process failed to finish normally'
        if expected is not None: assert len(shows)==expected, 'Unexpected native show events: '+str(shows)
    finally:
        if hook: user.UnhookWinEvent(hook)
        if process.poll() is None:
            process.kill();process.wait(timeout=5)
    return {'exe':str(exe),'exit_code':process.returncode,'native_show_events':shows,'show_count':len(shows)}

def main():
    sys.stdout.reconfigure(encoding='utf-8')
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('expected_shows',type=int,nargs='?')
    scenario = parser.add_mutually_exclusive_group()
    scenario.add_argument('--duplicate',action='store_true')
    scenario.add_argument('--self-check',action='store_true')
    options = parser.parse_args()
    exe = options.exe.resolve()
    env = os.environ.copy()
    windows = os.environ['SystemRoot']
    env['PATH'] = os.pathsep.join((str(Path(windows)/'System32'),windows))
    for name in list(env):
        if name.startswith(('GAMENOTIFY_DB_','GAMENOTIFY_REDIS_')) or name in ('QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QML2_IMPORT_PATH','QTDIR'):
            env.pop(name,None)
    env['QT_QPA_PLATFORM']='windows'
    with tempfile.TemporaryDirectory(prefix='gamenotify-window-check-') as prefs:
        env['GAMENOTIFY_PREFS_DIR']=prefs
        args = ['--smoke']; primary = None
        try:
            if options.duplicate or options.self_check:
                with socket.socket() as peer:
                    peer.bind(('127.0.0.1',0));port=peer.getsockname()[1]
                config = Path(prefs)/'client.json'
                config.write_text(json.dumps({'server_port':port,'start_local_service':options.self_check}),encoding='utf-8')
                args=['--self-check','--client-config',str(config)]
                if options.duplicate:
                    primary=subprocess.Popen([str(exe),'--client-config',str(config)],cwd=exe.parent,env=env,
                        stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,creationflags=subprocess.CREATE_NO_WINDOW)
                    deadline=time.monotonic()+8
                    while not list(Path(prefs).rglob('*.lock')):
                        assert primary.poll() is None and time.monotonic()<deadline,'Private primary did not register'
                        time.sleep(.02)
                    time.sleep(.15)
            result = trace(exe,env,args,options.expected_shows)
            result['scenario']='duplicate' if options.duplicate else 'self-check' if options.self_check else 'smoke'
        finally:
            if primary and primary.poll() is None:
                primary.kill();primary.wait(timeout=5) # Only our private offline QA primary.
    print(json.dumps(result,ensure_ascii=False,indent=2))

if __name__=='__main__': main()
