#include <QApplication>
#include "MainWindow.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("ImageProcessor");

    MainWindow window;
    window.resize(1100, 700);
    window.show();

    return app.exec();
}
