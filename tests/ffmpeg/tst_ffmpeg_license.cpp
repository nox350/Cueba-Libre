#include "ffmpeg/FfmpegInfo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QtTest>

#include <functional>

using namespace cueba;

// Critère N1 de la phase 3 : FFmpeg liée en LGPL 2.1+, aucune partie GPL ni non libre, et
// c'est bien la FFmpeg compilée par tools/build-ffmpeg.sh qui est chargée.
class TstFfmpegLicense : public QObject {
    Q_OBJECT
private slots:
    void everyLibraryIsLgpl21()
    {
        const auto checked = ffmpeg::checkLicense();
        QVERIFY2(checked.ok(), checked.ok() ? "" : qPrintable(checked.error().message));
        const ffmpeg::Info& info = checked.value();
        QCOMPARE(info.libraries.size(), size_t(4));
        for (const auto& lib : info.libraries) {
            QCOMPARE(lib.license, QStringLiteral("LGPL version 2.1 or later"));
            QCOMPARE(lib.runtimeVersion, lib.headerVersion);
        }
        qInfo("FFmpeg %s ; ./configure %s", qPrintable(info.version), qPrintable(info.configuration));
    }

    void configurationHasNoGplOrNonFreeOption()
    {
        const QString configuration = ffmpeg::info().configuration;
        QVERIFY(!configuration.isEmpty());
        for (const char* forbidden : {"--enable-gpl", "--enable-nonfree", "--enable-version3"})
            QVERIFY2(!configuration.contains(QLatin1String(forbidden)), forbidden);
        // Aucune bibliothèque externe de codec (--enable-libx264, --enable-libmp3lame…).
        QVERIFY2(!configuration.contains(QRegularExpression(QStringLiteral("--enable-lib"))), qPrintable(configuration));
        QVERIFY(configuration.contains(QLatin1String("--disable-autodetect")));
    }

    void loadedLibrariesComeFromOurBuild()
    {
        // Les bibliothèques FFmpeg réellement projetées en mémoire viennent du préfixe configuré.
#ifndef Q_OS_LINUX
        QSKIP("Lecture de /proc/self/maps : Linux seulement (ailleurs, voir le contrôle au démarrage).");
#endif
        QFile maps(QStringLiteral("/proc/self/maps"));
        QVERIFY(maps.open(QIODevice::ReadOnly));
        const QString root = QDir(QStringLiteral(CUEBA_FFMPEG_ROOT)).canonicalPath();
        QVERIFY(!root.isEmpty());
        QStringList loaded;
        for (const QByteArray& line : maps.readAll().split('\n')) {
            const QString path = QString::fromUtf8(line.mid(line.indexOf('/')));
            const QString name = QFileInfo(path).fileName();
            if (line.contains('/') && (name.startsWith(QLatin1String("libav")) || name.startsWith(QLatin1String("libsw"))))
                loaded << QFileInfo(path).canonicalFilePath();
        }
        QVERIFY(!loaded.isEmpty());
        for (const QString& path : loaded)
            QVERIFY2(path.startsWith(root + QLatin1Char('/')), qPrintable(path));
    }

    void checkRefusesGplNonFreeAndForeignBuilds()
    {
        // Le contrôle refuse vraiment : licence GPL, LGPL 3, option interdite, autre FFmpeg chargée.
        const ffmpeg::Info good = ffmpeg::info();
        const auto refused = [&](const std::function<void(ffmpeg::Info&)>& change, const char* expected) {
            ffmpeg::Info i = good;
            change(i);
            const auto r = ffmpeg::checkLicense(i);
            QVERIFY(!r.ok());
            QCOMPARE(r.error().code, ErrorCode::InvalidState);
            QVERIFY2(r.error().message.contains(QString::fromUtf8(expected)), qPrintable(r.error().message));
        };
        refused([](ffmpeg::Info& i) { i.libraries[1].license = QStringLiteral("GPL version 2 or later"); },
                "libavcodec est sous « GPL version 2 or later »");
        refused([](ffmpeg::Info& i) { i.libraries[0].license = QStringLiteral("LGPL version 3 or later"); },
                "libavutil");
        refused([](ffmpeg::Info& i) { i.configuration += QStringLiteral(" --enable-gpl"); }, "--enable-gpl");
        refused([](ffmpeg::Info& i) { i.configuration += QStringLiteral(" --enable-nonfree"); }, "--enable-nonfree");
        refused([](ffmpeg::Info& i) { i.libraries[2].runtimeVersion += 1; }, "une autre FFmpeg est utilisée");
        QVERIFY(ffmpeg::checkLicense(good).ok());
    }
};

QTEST_GUILESS_MAIN(TstFfmpegLicense)
#include "tst_ffmpeg_license.moc"
