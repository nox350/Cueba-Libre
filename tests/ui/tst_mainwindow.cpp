#include "MainWindow.h"

#include <QtTest>

class TstMainWindow : public QObject {
    Q_OBJECT
private slots:
    void titleIsCuebaLibre()
    {
        cueba::ui::MainWindow window;
        QCOMPARE(window.windowTitle(), QStringLiteral("Cueba - Libre"));
    }
};

QTEST_MAIN(TstMainWindow)
#include "tst_mainwindow.moc"
