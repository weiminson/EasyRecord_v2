#include "MainWindow.h"
#include "Theme.h"

#include <QApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("EasyRecord"));
    QApplication::setOrganizationName(QStringLiteral("EasyRecord"));
    er::applyTheme(app);
    er::MainWindow window;
    window.show();
    return app.exec();
}
