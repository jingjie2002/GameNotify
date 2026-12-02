"""Real packaged Windows entry/lifecycle checks, with isolated data and child processes."""
from datetime import datetime, timedelta, timezone
import importlib.util
import json
import os
from pathlib import Path
import secrets
import shutil
import socket
import socketserver
import subprocess
import threading
import time
import uuid
import zipfile
import auth_test_support as support

spec=importlib.util.spec_from_file_location('stage5b',Path(__file__).with_name('stage5b-auth-integration.py'))
server=importlib.util.module_from_spec(spec);spec.loader.exec_module(server)

def clean_environment(source):
    child=source.copy()
    child['PATH']=os.pathsep.join((str(Path(os.environ['SystemRoot'])/'System32'),os.environ['SystemRoot']))
    for name in ('QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QML2_IMPORT_PATH','QTDIR','QT_QPA_PLATFORMTHEME'):
        child.pop(name,None)
    for name in list(child):
        if name.startswith('GAMENOTIFY_DB_') or name.startswith('GAMENOTIFY_REDIS_') or name=='GAMENOTIFY_ACCOUNT_PASSWORD':child.pop(name,None)
    child['QT_QPA_PLATFORM']='windows'
    return child

def wait_until(test,message,seconds=25):
    limit=time.monotonic()+seconds
    while time.monotonic()<limit:
        if test():return
        time.sleep(.1)
    raise AssertionError(message)

def hello(port):
    try:
        with support.peer_at(port,authenticate=False) as peer:
            peer.settimeout(1)
            value=support.exchange_raw(peer,support.request('hello',{}))
            return value.get('data') if value.get('ok') else None
    except (OSError,AssertionError):return None

class Blackhole(socketserver.ThreadingTCPServer):
    allow_reuse_address=True
    daemon_threads=True
class Ignore(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.settimeout(8)
        try:
            while self.request.recv(2048):pass
        except OSError:pass

def main():
    out=support.ROOT/'out/stage5d';out.mkdir(parents=True,exist_ok=True)
    result_file=out/'release-integration.json';result_file.write_text('{"passed":false}',encoding='utf-8')
    env = support.environment()
    env["GAMENOTIFY_SCHEDULER"] = "mysql"
    support.prepare_admin(env)
    local_record=json.loads((out/'package-local.json').read_text(encoding='utf-8-sig'))
    client_record=json.loads((out/'package-client.json').read_text(encoding='utf-8-sig'))
    tag=uuid.uuid4().hex[:12];qa=out/('qa-'+tag)
    local=qa/'local';client=qa/'client'
    shutil.copytree(local_record['directory'],local)
    shutil.copytree(client_record['directory'],client)
    for folder in (local,client):shutil.copyfile(support.BUILD/'gamenotify_lifecycle_test.exe',folder/'gamenotify_lifecycle_test.exe')
    configured=json.loads((local/'service/config/db.json').read_text(encoding='utf-8-sig'))
    configured['scheduler']='mysql'
    dbfile=local/'service/config/db.json'
    dbfile.write_text(json.dumps(configured),encoding='utf-8')
    player=str(980000000+secrets.randbelow(10000000));username='qa5d_p_'+tag;password=secrets.token_urlsafe(24)
    (qa/'fixtures.json').write_text(json.dumps({'tag':tag,'player':player,'username':username}),encoding='utf-8')
    before_ids=set(support.sql(env,'SELECT id FROM notices'))
    notices=[];owned_player=False;owned_account=False;process=external=None
    runs=[]
    child=clean_environment(env)
    child.update(GAMENOTIFY_TEST_TAG=tag,GAMENOTIFY_TEST_PLAYER_ID=player,GAMENOTIFY_TEST_PLAYER_USERNAME=username,
                 GAMENOTIFY_TEST_PLAYER_PASSWORD=password,GAMENOTIFY_TEST_SCREEN_DIR=str(out/'screens'))

    def config(folder,port,start):
        path=folder/'config/client.json'
        path.write_text(json.dumps({'server_port':port,'start_local_service':start}),encoding='utf-8')
        return path
    def native(folder,mode,port,start=True,expected=None):
        conf=config(folder,port,start)
        settings=child.copy();settings['GAMENOTIFY_PREFS_DIR']=str(qa/('prefs-'+mode+'-'+str(port)))
        if expected:settings['GAMENOTIFY_TEST_EXPECT_ERROR']=expected
        value=subprocess.run([str(folder/'gamenotify_lifecycle_test.exe'),str(conf),mode],cwd=folder,env=settings,
                             capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=95,creationflags=subprocess.CREATE_NO_WINDOW)
        suffix=mode+'-'+str(port)
        (out/(suffix+'.stdout.log')).write_text(value.stdout,encoding='utf-8')
        (out/(suffix+'.stderr.log')).write_text(value.stderr,encoding='utf-8')
        print(value.stdout,flush=True)
        assert value.returncode==0,'native '+mode+' failed; '+value.stderr[-1800:]
        runs.append({'mode':mode,'expected_error':expected,'exit_code':0,'checks':[line[5:] for line in value.stdout.splitlines() if line.startswith('PASS ')]})

    try:
        for record in (local_record,client_record):
            with zipfile.ZipFile(record['archive']) as archive:
                paths=archive.namelist()
                assert not any(path.endswith('/service/config/db.json') for path in paths),'archive contains local DB credentials'
                if record['profile']=='client':assert not any('/service/' in path or path.endswith('libmysql.dll') for path in paths),'client archive contains service files'
        assert not (client/'service').exists(),'client directory contains a service config'
        print('PASS both archives omit local DB config; client package has no service/MySQL files',flush=True)
        for folder in (local,client):
            settings=child.copy();settings['GAMENOTIFY_PREFS_DIR']=str(qa/('smoke-'+folder.name))
            value=subprocess.run([str(folder/'GameNotify.exe'),'--smoke'],cwd=folder,env=settings,capture_output=True,timeout=20,creationflags=subprocess.CREATE_NO_WINDOW)
            assert value.returncode==0,'clean PATH packaged GUI failed'
        print('PASS both packaged GUI entries load with only Windows directories on PATH',flush=True)
        support.sql(env,'INSERT INTO players(id,display_name) VALUES ('+player+','+support.sql_string('QA5D '+tag)+')');owned_player=True
        support.account_command(env,'create',username,password,'player',player);owned_account=True
        port=server.free_port();native(local,'owned',port)
        assert hello(port) is None,'owned service survived confirmed exit'
        rows=support.sql(env,'SELECT id,status FROM notices WHERE title='+support.sql_string('Qt5D-'+tag+'-future'))
        assert len(rows)==1 and rows[0].split('\t')[1]=='scheduled','future task not preserved on exit'
        notices.append(rows[0].split('\t')[0])
        time.sleep(7)
        # Actual product process: duplicate activation, overdue recovery, then abrupt parent death.
        settings=child.copy();settings['GAMENOTIFY_PREFS_DIR']=str(qa/'product-restart-prefs')
        process=subprocess.Popen([str(local/'GameNotify.exe')],cwd=local,env=settings,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,creationflags=subprocess.CREATE_NO_WINDOW)
        wait_until(lambda:hello(port) is not None,'actual product did not start service')
        duplicate=subprocess.run([str(local/'GameNotify.exe'),'--self-check'],cwd=local,env=settings,capture_output=True,timeout=8,creationflags=subprocess.CREATE_NO_WINDOW)
        duplicate_state={'duplicate_exit_code':duplicate.returncode,'primary_exit_code':process.poll()}
        (out/'product-duplicate.json').write_text(json.dumps(duplicate_state,indent=2),encoding='utf-8')
        assert duplicate.returncode==0 and process.poll() is None,'actual duplicate entry failed: '+json.dumps(duplicate_state)
        wait_until(lambda:support.sql(env,'SELECT status FROM notices WHERE id='+notices[0])==['succeeded'],'overdue task not recovered')
        assert support.sql(env,'SELECT COUNT(*) FROM inbox_messages WHERE notice_id='+notices[0])==['1'],'recovery duplicated message'
        process.kill();process.wait(timeout=5);process=None
        wait_until(lambda:hello(port) is None,'owned service orphaned after actual parent death')
        print('PASS actual product duplicate, restart overdue delivery and parent-death service cleanup',flush=True)
        native(local,'recovery',server.free_port())
        # Reuse and unavailable tray: player installation has no service executable or database config.
        reuse_port=server.free_port();external=server.launch(env,reuse_port)
        native(client,'reuse',reuse_port,False)
        assert hello(reuse_port) and external.poll() is None,'reused independent service stopped on client exit'
        with support.peer_at(reuse_port) as admin:
            due = datetime.now(timezone.utc) + timedelta(seconds=2)
            response = server.exchange(admin, "create_notice", {
                "title": "Qt5D-" + tag + "-independent",
                "body": "独立服务在桌面退出后继续调度",
                "execute_at": due.isoformat(timespec="milliseconds").replace("+00:00", "Z"),
                "player_ids": [player],
            })
            assert response["ok"], "independent scheduled notice was not accepted"
            independent_id = response["data"]["id"]
            notices.append(independent_id)
        wait_until(lambda: support.sql(env, "SELECT status FROM notices WHERE id=" + independent_id) == ["succeeded"],
                   "independent service did not deliver while the client was closed", seconds=9)
        receipts = support.sql(env, "SELECT m.player_id,TIMESTAMPDIFF(MICROSECOND,n.execute_at,m.created_at) "
                               "FROM inbox_messages m JOIN notices n ON n.id=m.notice_id WHERE n.id=" + independent_id)
        assert len(receipts) == 1, "independent service did not deliver exactly one message"
        recipient, delay_us = receipts[0].split("\t")
        assert recipient == player and 0 <= int(delay_us) <= 5_000_000, "independent delivery missed its recipient or time window"
        print(f"PASS independent service delivered with client closed (delay={int(delay_us) / 1000:.1f} ms)", flush=True)
        native(client,'no-tray',reuse_port,False)
        assert hello(reuse_port) and external.poll() is None,'no-tray client stopped independent service'
        native(local,'failure',reuse_port,True,'独立运行')
        assert hello(reuse_port) and external.poll() is None,'full package took over an unrelated service'
        server.stop(external);external=None
        # Protocol occupancy is tested against our own blackhole, never another user's process.
        with Blackhole(('127.0.0.1',0),Ignore) as fake:
            thread=threading.Thread(target=fake.serve_forever,daemon=True);thread.start()
            try:native(local,'failure',fake.server_address[1],True,'端口')
            finally:fake.shutdown();thread.join(timeout=2)
        bad=configured.copy();bad['db_port']=server.free_port();dbfile.write_text(json.dumps(bad),encoding='utf-8')
        native(local,'failure',server.free_port(),True,'数据库')
        dbfile.unlink();native(local,'failure',server.free_port(),True,'配置')
        dbfile.write_text(json.dumps(configured),encoding='utf-8')
        native(client,'failure',server.free_port(),False,'尚未启动')
        # Substitute only the private QA service copy; production packages are untouched.
        service_exe=local/'service/gamenotify_server.exe';saved_exe=local/'service/gamenotify_server.real.exe'
        service_exe.replace(saved_exe)
        try:
            shutil.copyfile(support.BUILD/'gamenotify_unresponsive_service_test.exe',service_exe)
            native(local,'failure',server.free_port(),True,'超时')
        finally:
            if service_exe.exists():service_exe.unlink()
            saved_exe.replace(service_exe)
        print('PASS startup timeout and bounded cleanup of an unresponsive owned service',flush=True)
        # Real entry self-check confirms normal owned shutdown after configuration repair.
        ready_port=server.free_port();conf=config(local,ready_port,True)
        settings=child.copy();settings['GAMENOTIFY_PREFS_DIR']=str(qa/'final-self-check-prefs')
        value=subprocess.run([str(local/'GameNotify.exe'),'--self-check','--client-config',str(conf)],cwd=local,env=settings,capture_output=True,timeout=30,creationflags=subprocess.CREATE_NO_WINDOW)
        assert value.returncode==0 and hello(ready_port) is None,'repaired actual entry did not stop owned service'
        print('PASS readable occupied-port/DB/missing-config/offline failures and repaired real entry',flush=True)
    finally:
        server.stop(process);server.stop(external)
        notices+=support.sql(env,'SELECT id FROM notices WHERE title IN ('+','.join(support.sql_string('Qt5D-'+tag+'-'+name) for name in ('immediate','future','independent'))+')')
        if notices:
            ids=','.join(set(notices))
            support.sql(env,'START TRANSACTION; DELETE FROM notice_events WHERE notice_id IN ('+ids+'); DELETE FROM inbox_messages WHERE notice_id IN ('+ids+'); DELETE FROM notice_targets WHERE notice_id IN ('+ids+'); DELETE FROM notices WHERE id IN ('+ids+'); COMMIT;')
        if owned_account:support.sql(env,'DELETE FROM app_accounts WHERE username='+support.sql_string(username))
        if owned_player:support.sql(env,'DELETE FROM players WHERE id='+player)
        if dbfile.exists():dbfile.unlink() # Remove only this run's copied service credential file.
    assert before_ids.issubset(set(support.sql(env,'SELECT id FROM notices'))),'preexisting notice IDs removed'
    print('PASS isolated release QA data cleaned and existing notice IDs retained',flush=True)
    result_file.write_text(json.dumps({'passed':True,'runs':runs,'clean_windows_path':True,'archives_without_local_db_config':True,
        'client_has_no_service_or_mysql':True,'normal_and_parent_death_cleanup':True,'overdue_recovery_single_message':True,
        'independent_delivery_after_client_exit':True,
        'qa_data_cleaned':True,'preexisting_notices':len(before_ids),'screens':sorted(p.name for p in (out/'screens').glob('*.png'))},ensure_ascii=False,indent=2)+'\n',encoding='utf-8')

if __name__=='__main__':main()
