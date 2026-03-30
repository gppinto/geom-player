#include <QApplication>
#include "GeomWindow.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("G-OM Geometry Sound Player");
    app.setOrganizationName("disloopia");

    GeomWindow w;
    w.show();

    return app.exec();
}
