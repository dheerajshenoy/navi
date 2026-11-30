#include "Navi.hpp"
#include "argparse.hpp"

#include <QApplication>

void
initArgs(argparse::ArgumentParser &parser)
{
    parser.add_argument("paths")
        .help("Paths to the directory to navigate")
        .metavar("PATH(s)")
        .remaining()
        .default_value(std::string("."));
}

int
main(int argc, char **argv)
{
    argparse::ArgumentParser parser(PROJECT_NAME, PROJECT_VERSION);
    initArgs(parser);

    try
    {
        parser.parse_args(argc, argv);
    }
    catch (const std::runtime_error &err)
    {
        std::cerr << err.what() << std::endl;
        std::cerr << parser;
        exit(1);
    }

    QApplication app(argc, argv);

    // "hicolor" is only Qt's last-resort theme and has no MIME/folder icons,
    // so treat it like "no theme" and pick the first installed one that has
    // a folder icon.
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == "hicolor")
    {
        for (const char *name :
             {"Papirus-Dark", "Papirus", "breeze", "Adwaita"})
        {
            QIcon::setThemeName(name);
            if (QIcon::hasThemeIcon("folder"))
                break;
        }
    }

    Navi navi(parser);
    app.exec();
}
