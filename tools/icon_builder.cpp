#include "launcher/icon.h"
#include <QApplication>
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    if(argc!=2)return 2;
    return gamenotify::launcher::applicationIcon().pixmap(64,64).toImage().save(QString::fromLocal8Bit(argv[1]),"ICO")?0:1;
}
