#include <QApplication>
#include <QLabel>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QLabel window("Testament - Iron Gate Labs");
    window.setWindowTitle("Testament T0");
    window.setAlignment(Qt::AlignCenter);
    window.resize(800, 500);

    window.setStyleSheet(
        "background-color: #21170f;"
        "color: #d4af37;"
        "font-family: serif;"
        "font-size: 32px;"
    );

    window.show();
    return app.exec();
}
