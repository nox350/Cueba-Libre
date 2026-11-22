#include "log/Log.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <thread>
#include <vector>

using namespace cueba;

namespace {

QStringList readLines(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

// Le gestionnaire installé en premier par le test : il remplace stderr pour ne pas noyer la sortie.
int g_forwarded = 0;
void countingHandler(QtMsgType, const QMessageLogContext&, const QString&) { ++g_forwarded; }

} // namespace

class TstLog : public QObject {
    Q_OBJECT
private slots:
    void lineFormat()
    {
        const QDateTime when(QDate(2026, 11, 22), QTime(14, 3, 12, 345), QTimeZone::fromSecondsAheadOfUtc(3600));
        QCOMPARE(log::formatLine(QtWarningMsg, "cueba.commands", QStringLiteral("Refusé : « 1 »"), when),
                 QStringLiteral("2026-11-22T14:03:12.345+01:00 WARN  cueba.commands: Refusé : « 1 »\n"));
        QCOMPARE(log::formatLine(QtCriticalMsg, nullptr, QStringLiteral("a\nb"), when),
                 QStringLiteral("2026-11-22T14:03:12.345+01:00 ERROR default: a\n    b\n"));
    }

    void writesCategoriesAndForwards()
    {
        QTemporaryDir dir;
        const QtMessageHandler before = qInstallMessageHandler(countingHandler);
        g_forwarded = 0;
        {
            auto logger = log::FileLogger::start({dir.path(), 5});
            QVERIFY2(logger.ok(), logger.ok() ? "" : qPrintable(logger.error().message));
            QVERIFY(logger.value()->filePath().startsWith(dir.path()));
            qCInfo(lcEngine) << "GO" << 3;
            qCWarning(lcCommands, "Accentué : été");
            logger.value()->flush();
            const QStringList lines = readLines(logger.value()->filePath());
            QCOMPARE(lines.size(), 2);
            QVERIFY(lines[0].contains(QStringLiteral(" INFO  cueba.engine: GO 3")));
            QVERIFY(lines[1].contains(QStringLiteral(" WARN  cueba.commands: Accentué : été")));
            QCOMPARE(g_forwarded, 2); // le gestionnaire précédent reçoit toujours les messages

            auto second = log::FileLogger::start({dir.path(), 5});
            QVERIFY(!second.ok());
            QCOMPARE(second.error().code, ErrorCode::InvalidState);
        }
        // Le gestionnaire précédent est rétabli.
        qInfo("après");
        QCOMPARE(g_forwarded, 3);
        qInstallMessageHandler(before);
    }

    void criticalIsOnDiskImmediately()
    {
        QTemporaryDir dir;
        const QtMessageHandler before = qInstallMessageHandler(countingHandler);
        auto logger = log::FileLogger::start({dir.path(), 5});
        QVERIFY(logger.ok());
        qCCritical(lcApp, "panne grave");
        // Pas de flush() : l'appel ne rend la main qu'une fois la ligne écrite.
        const QStringList lines = readLines(logger.value()->filePath());
        QCOMPARE(lines.size(), 1);
        QVERIFY(lines[0].contains(QStringLiteral("ERROR cueba.app: panne grave")));
        logger.value().reset();
        qInstallMessageHandler(before);
    }

    void concurrentWritersProduceWholeLines()
    {
        QTemporaryDir dir;
        const QtMessageHandler before = qInstallMessageHandler(countingHandler);
        QString path;
        constexpr int kThreads = 8;
        constexpr int kPerThread = 2000;
        {
            auto logger = log::FileLogger::start({dir.path(), 5});
            QVERIFY(logger.ok());
            path = logger.value()->filePath();
            std::vector<std::thread> threads;
            for (int t = 0; t < kThreads; ++t)
                threads.emplace_back([t] {
                    for (int i = 0; i < kPerThread; ++i)
                        qCInfo(lcEngine, "t%d m%d", t, i);
                });
            for (auto& th : threads)
                th.join();
        } // la destruction écrit tout ce qui reste
        qInstallMessageHandler(before);

        const QStringList lines = readLines(path);
        QCOMPARE(lines.size(), kThreads * kPerThread);
        const QRegularExpression re(QStringLiteral(R"(^\S+ INFO  cueba\.engine: t(\d) m(\d+)$)"));
        std::vector<int> next(kThreads, 0);
        for (const QString& line : lines) {
            const auto m = re.match(line);
            QVERIFY2(m.hasMatch(), qPrintable(line));
            const int t = m.captured(1).toInt();
            QCOMPARE(m.captured(2).toInt(), next[t]++); // ordre conservé par thread
        }
    }

    void keepsOnlyRecentSessions()
    {
        QTemporaryDir dir;
        QDir d(dir.path());
        for (int i = 0; i < 6; ++i) {
            QFile f(d.filePath(QStringLiteral("cueba-libre-2020010%1-000000-000-1.log").arg(i)));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        QFile other(d.filePath(QStringLiteral("autre.txt")));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.close();

        const QtMessageHandler before = qInstallMessageHandler(countingHandler);
        auto logger = log::FileLogger::start({dir.path(), 3});
        QVERIFY(logger.ok());
        const QStringList kept = d.entryList({QStringLiteral("cueba-libre-*.log")}, QDir::Files, QDir::Name);
        QCOMPARE(kept.size(), 3);
        QVERIFY(kept.contains(QFileInfo(logger.value()->filePath()).fileName()));
        QVERIFY(kept.contains(QStringLiteral("cueba-libre-20200105-000000-000-1.log")));
        QVERIFY(d.exists(QStringLiteral("autre.txt"))); // aucun autre fichier n'est touché
        logger.value().reset();
        qInstallMessageHandler(before);
    }

    void unwritableDirectoryFails()
    {
        QTemporaryDir dir;
        QFile blocker(dir.filePath(QStringLiteral("fichier")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        auto logger = log::FileLogger::start({dir.filePath(QStringLiteral("fichier/logs")), 3});
        QVERIFY(!logger.ok());
        QCOMPARE(logger.error().code, ErrorCode::IoError);
    }

    void defaultDirectoryIsStateLocation()
    {
        QVERIFY(log::defaultDirectory().endsWith(QStringLiteral("/cueba-libre/logs")));
    }
};

QTEST_GUILESS_MAIN(TstLog)
#include "tst_log.moc"
