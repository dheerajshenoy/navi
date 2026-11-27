#include "Navi.hpp"
#include <QApplication>

int
main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Navi navi;
    app.exec();
}
