#include "MainWindow.h"

#include <QApplication>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Appfantasi"));
    QCoreApplication::setApplicationName(QStringLiteral("LANChat"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    MainWindow window;
    window.show();
    return app.exec();
}
