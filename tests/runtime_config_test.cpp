#include "launcher/runtime_config.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <iostream>

void expect(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    try{
        QTemporaryDir temp;expect(temp.isValid(),"temporary directory failed");
        const QString file=temp.filePath("client.json");
        auto write=[&](const QJsonObject& object){QFile output(file);expect(output.open(QIODevice::WriteOnly),"write failed");output.write(QJsonDocument(object).toJson());};
        gamenotify::launcher::ClientConfig config;QString error;
        write({{"server_port",45832},{"start_local_service",false}});
        expect(gamenotify::launcher::loadClientConfig(temp.path(),file,&config,&error)&&!config.startLocalService&&config.port==45832,"client-only configuration failed");
        for(const QJsonObject& bad:{QJsonObject{{"server_port",0}},QJsonObject{{"server_port",1.25}},QJsonObject{{"start_local_service","false"}},QJsonObject{{"db_password","must-not-be-a-client-setting"}}}){
            write(bad);expect(!gamenotify::launcher::loadClientConfig(temp.path(),file,&config,&error),"invalid or secret-bearing client configuration accepted");
        }
        const QString before=qEnvironmentVariable("GAMENOTIFY_DB_PASSWORD");
        config.serviceConfig=file;
        write({{"db_user","runtime_test"},{"db_password","only-in-child-env"}});
        QProcessEnvironment child;
        expect(gamenotify::launcher::serviceEnvironment(config,&child,&error),"service environment failed");
        expect(child.value("GAMENOTIFY_DB_PASSWORD")=="only-in-child-env"&&qEnvironmentVariable("GAMENOTIFY_DB_PASSWORD")==before,"service secrets changed parent environment");
        std::cout<<"PASS client-only config, malformed/secret rejection and child-only DB environment\n";return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
