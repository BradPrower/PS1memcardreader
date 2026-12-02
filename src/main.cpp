#include <QApplication>
#include "MainWindow.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("PS1 Memcard Reader");
    MainWindow w;
    w.show();
    for (int i = 1; i < argc; ++i) w.openPath(QString::fromLocal8Bit(argv[i]));
    return app.exec();
}
