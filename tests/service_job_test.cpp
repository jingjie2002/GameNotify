#include "launcher/service_job.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>
#include <windows.h>

void expect(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    gamenotify::launcher::ServiceJob job;
    QProcess process;HANDLE leaf=nullptr;
    try{
        QTemporaryDir directory;expect(directory.isValid(),"temporary directory unavailable");
        const QString marker=QDir(directory.path()).filePath("child.pid");
        expect(job.prepare(),"job creation failed");
        process.setCreateProcessArgumentsModifier([&](QProcess::CreateProcessArguments* args){job.configure(args);});
        auto environment=QProcessEnvironment::systemEnvironment();environment.insert("GAMENOTIFY_TEST_CHILD_MARKER",marker);process.setProcessEnvironment(environment);
        process.start(app.applicationDirPath()+"/gamenotify_unresponsive_service_test.exe",{"--spawn-child"});
        expect(process.waitForStarted(3000),"job-bound parent failed to start");
        QElapsedTimer time;time.start();while(!QFile::exists(marker)&&time.elapsed()<3000)QThread::msleep(10);
        QFile file(marker);expect(file.open(QIODevice::ReadOnly),"child marker absent");
        const DWORD pid=file.readAll().toUInt();file.close();expect(pid!=0,"child PID invalid");
        leaf=OpenProcess(SYNCHRONIZE,FALSE,pid);expect(leaf!=nullptr,"child process absent");
        expect(WaitForSingleObject(leaf,0)==WAIT_TIMEOUT&&!job.empty(),"fixture not live in job");
        job.clear();
        expect(process.waitForFinished(3000),"closing job left root process");
        expect(WaitForSingleObject(leaf,3000)==WAIT_OBJECT_0,"closing job left descendant process");
        CloseHandle(leaf);leaf=nullptr;
        std::cout<<"PASS atomic job creation and last-handle close reclaim root plus unresponsive descendant\n";return 0;
    }catch(const std::exception& error){job.clear();if(leaf)CloseHandle(leaf);std::cerr<<error.what()<<std::endl;return 1;}
}
