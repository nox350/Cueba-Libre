#include "platform/SleepInhibitor.h"

#include <QProcess>
#include <QtTest>

using namespace cueba;

// Blocage de la mise en veille auprès du vrai systemd-logind. Ne s'exécute que si
// CUEBA_TEST_LOGIND=1 : ctest ne pose jamais de verrou système sans qu'on le demande. Le verrou
// est relâché à la fin ; il ne met jamais la machine en veille.
class TstPlatform : public QObject {
    Q_OBJECT

    static QString inhibitors()
    {
        QProcess p;
        p.start(QStringLiteral("systemd-inhibit"), {QStringLiteral("--list"), QStringLiteral("--no-pager")});
        p.waitForFinished(5000);
        return QString::fromUtf8(p.readAllStandardOutput());
    }

private slots:
    void initTestCase()
    {
        if (qgetenv("CUEBA_TEST_LOGIND") != "1")
            QSKIP("Intégration logind non demandée (CUEBA_TEST_LOGIND=1 pour l'exécuter)");
    }

    void blocksSleepUntilReleased()
    {
        const QString reason = QStringLiteral("Essai tst_platform %1").arg(QCoreApplication::applicationPid());
        auto inhibitor = createLogindSleepInhibitor();
        std::optional<Result<void>> answer;
        inhibitor->acquire(reason, [&](Result<void> r) { answer = std::move(r); });
        QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), 5000);
        QVERIFY2(answer->ok(), answer->ok() ? "" : qPrintable(answer->error().message));
        QVERIFY(inhibitor->isActive());
        const QString listed = inhibitors();
        QVERIFY2(listed.contains(reason), qPrintable(listed));
        for (const QString& line : listed.split(QLatin1Char('\n')))
            if (line.contains(reason)) {
                qInfo("%s", qPrintable(line.simplified()));
                QVERIFY(line.contains(QStringLiteral("sleep:idle")));
                QVERIFY(line.contains(QStringLiteral("block")));
            }
        inhibitor->release();
        QVERIFY(!inhibitor->isActive());
        QTRY_VERIFY_WITH_TIMEOUT(!inhibitors().contains(reason), 3000);

        // Relâché avant la réponse : aucun verrou ne reste, et le rappel n'arrive pas.
        bool called = false;
        inhibitor->acquire(reason, [&](Result<void>) { called = true; });
        inhibitor->release();
        QTest::qWait(500);
        QVERIFY(!called);
        QVERIFY(!inhibitor->isActive());
        QVERIFY(!inhibitors().contains(reason));
    }
};

QTEST_GUILESS_MAIN(TstPlatform)
#include "tst_platform.moc"
