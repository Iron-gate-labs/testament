#include <QApplication>
#include <QEventLoop>
#include <QPainter>
#include <QSettings>
#include <QSplashScreen>
#include <memory>
#include "mainwindow.h"
#include "testamenticon.h"
#include "applicationtheme.h"
#include "cathedralchrome.h"

namespace {
QPixmap startupArt()
{
    QPixmap background(":/testament-artwork/welcome/welcome_640x360.png");
    if (background.isNull()) {
        background = QPixmap(640, 360);
        background.fill(QColor("#121418"));
    }
    QPainter painter(&background);
    if (selectedApplicationTheme() == ApplicationTheme::Illuminated) {
        const QPixmap desk(":/testament-cathedral/art/cloister-lectern.jpg");
        if (!desk.isNull()) painter.drawPixmap(QRect(0, 208, 640, 152), desk);
        painter.fillRect(0, 300, 640, 60, QColor(34,18,9,235));
        CathedralHeader heading;
        heading.resize(640, 86);
        heading.render(&painter, QPoint(0, 0));
        QFont caption("DejaVu Serif");
        caption.setPixelSize(15);
        painter.setFont(caption);
        painter.setPen(QColor("#f5d58f"));
        painter.drawText(QRect(0, 289, 640, 35), Qt::AlignCenter, "Iron Gate Labs");
        return background;
    }
    painter.fillRect(0, 182, background.width(), 178, QColor(18, 20, 24, 239));
    painter.drawPixmap(23, 202, testamentIcon().pixmap(72, 72));
    auto heading = painter.font();
    heading.setPixelSize(38);
    heading.setBold(true);
    painter.setFont(heading);
    painter.setPen(QColor("#ffdf98"));
    painter.drawText(111, 238, "Testament");
    auto caption = painter.font();
    caption.setPixelSize(17);
    caption.setBold(false);
    painter.setFont(caption);
    painter.drawText(113, 263, "Iron Gate Labs");
    return background;
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    app.setApplicationName("Testament");
    app.setOrganizationName("Iron Gate Labs");
    app.setApplicationVersion(QStringLiteral(TESTAMENT_RELEASE_VERSION));

    std::unique_ptr<QSplashScreen> splash;
    if (QSettings().value("appearance/splash", true).toBool()
        && !app.arguments().contains("--no-splash")
        && QGuiApplication::platformName() != "offscreen") {
        splash = std::make_unique<QSplashScreen>(startupArt());
        splash->show();
    }
    MainWindow window(nullptr, [&](const QString &stage) {
        if (!splash) return;
        splash->showMessage(stage, Qt::AlignBottom | Qt::AlignHCenter, QColor("#fff3d5"));
        app.processEvents(QEventLoop::ExcludeUserInputEvents);
    });
    window.show();
    if (splash) splash->finish(&window);

    return app.exec();
}
