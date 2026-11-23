#include "TestAudioFiles.h"
#include "audio/SourceReader.h"
#include "media_library/MediaProbeService.h"

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <mutex>

using namespace cueba;
using namespace cueba::test;

// Sondage en arrière-plan (étape 6a) : durée exacte, fichiers absents ou illisibles, cache, et
// fichier d'une heure sans jamais bloquer l'appelant.
class TstMediaLibrary : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString file(const char* name) const { return m_dir.filePath(QString::fromLatin1(name)); }
    static QString mp3() { return QStringLiteral(CUEBA_TEST_DATA_DIR "/sine1k_44k1_stereo_0s5.mp3"); }

    struct Listener {
        std::mutex mutex;
        std::vector<MediaFileInfo> seen;
        void attach(media::MediaProbeService& s)
        {
            s.setListener([this](const MediaFileInfo& i) {
                std::lock_guard lock(mutex);
                seen.push_back(i);
            });
        }
        int count(const QString& path)
        {
            std::lock_guard lock(mutex);
            return int(std::count_if(seen.begin(), seen.end(), [&](const MediaFileInfo& i) { return i.path == path; }));
        }
    };

private slots:
    void exactDurationsMissingAndUnreadable()
    {
        const QString wav = file("ton.wav");
        QVERIFY(writeTones({wav, "wav", "pcm_s16le", 48000, 2, 72000, {440.0, 660.0}, 0.3}).isEmpty()); // 1,5 s
        const QString text = file("faux.wav");
        {
            QFile f(text);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("ceci n'est pas un fichier audio");
        }
        media::MediaProbeService s;
        Listener l;
        l.attach(s);
        for (const QString& p : {wav, mp3(), file("absent.wav"), text})
            s.request(p);
        QTRY_VERIFY(s.cached(wav) && s.cached(mp3()) && s.cached(file("absent.wav")) && s.cached(text));

        const auto w = *s.cached(wav);
        QCOMPARE(w.status, MediaFileInfo::Status::Ready);
        QCOMPARE(w.duration, std::optional<MediaTime>(MediaTime(1500000)));
        QVERIFY(w.durationFromHeader);
        QCOMPARE(w.channels, 2);
        const auto m = *s.cached(mp3());
        QCOMPARE(m.status, MediaFileInfo::Status::Ready);
        QVERIFY(!m.durationFromHeader);
        const auto frames = audio::countFrames(mp3());
        QCOMPARE(m.duration, std::optional<MediaTime>(MediaTime(frames.value() * 1000000 / 44100)));
        QCOMPARE(s.cached(file("absent.wav"))->status, MediaFileInfo::Status::Missing);
        QVERIFY(s.cached(file("absent.wav"))->error.contains(QStringLiteral("introuvable")));
        QCOMPARE(s.cached(text)->status, MediaFileInfo::Status::Unreadable);
        QVERIFY(!s.cached(text)->error.isEmpty());
        QTRY_COMPARE(l.count(wav), 1);

        // Cache : fichier inchangé, rien n'est relu ni signalé.
        const int probes = s.probesDone();
        s.request(wav);
        s.request(wav);
        QTest::qWait(200);
        QCOMPARE(s.probesDone(), probes);
        QCOMPARE(l.count(wav), 1);
        // Fichier remplacé (autre durée) : relu et signalé.
        QTest::qWait(1100); // date de modification à la seconde sur certains systèmes de fichiers
        QVERIFY(writeTones({wav, "wav", "pcm_s16le", 48000, 2, 24000, {440.0, 660.0}, 0.3}).isEmpty());
        s.request(wav);
        QTRY_COMPARE(l.count(wav), 2);
        QCOMPARE(s.cached(wav)->duration, std::optional<MediaTime>(MediaTime(500000)));
        // Fichier supprimé : signalé comme introuvable.
        QVERIFY(QFile::remove(wav));
        s.request(wav);
        QTRY_COMPARE(s.cached(wav)->status, MediaFileInfo::Status::Missing);
    }

    void oneHourFilesNeverBlockTheCaller()
    {
        // Une heure en WAV (durée lue dans l'en-tête) et une heure de MP3 (décompte complet).
        // Le MP3 est fait de 7 200 copies du MP3 de test mises bout à bout : un flux valide, dont
        // l'en-tête (celui de la première copie) annonce 0,5 s. Seul le décompte donne la vraie durée.
        const QString wav = file("heure.wav");
        QVERIFY(writeTones({wav, "wav", "pcm_s16le", 8000, 1, 8000L * 3600, {440.0}, 0.3}).isEmpty());
        const QString longMp3 = file("heure.mp3");
        {
            QFile in(mp3());
            QVERIFY(in.open(QIODevice::ReadOnly));
            const QByteArray one = in.readAll();
            QFile out(longMp3);
            QVERIFY(out.open(QIODevice::WriteOnly));
            for (int i = 0; i < 7200; ++i)
                out.write(one);
        }
        const auto announced = audio::probe(longMp3);
        QVERIFY(announced.ok());

        media::MediaProbeService s;
        QElapsedTimer t;
        t.start();
        s.request(longMp3);
        s.request(wav);
        const qint64 requestNs = t.nsecsElapsed();
        QVERIFY2(requestNs < 5'000'000, qPrintable(QString::number(requestNs))); // rend la main aussitôt
        QVERIFY(!s.cached(longMp3)); // le décompte est encore en cours : rien d'inventé entre-temps
        QTRY_VERIFY_WITH_TIMEOUT(s.cached(longMp3) && s.cached(wav), 120000);
        const qint64 ms = t.elapsed();

        const auto w = *s.cached(wav);
        QVERIFY(w.durationFromHeader);
        QCOMPARE(w.duration, std::optional<MediaTime>(MediaTime(3600LL * 1000000)));
        const auto m = *s.cached(longMp3);
        QCOMPARE(m.status, MediaFileInfo::Status::Ready);
        QVERIFY(!m.durationFromHeader);
        // Chaque copie apporte ses trames brutes (délai et remplissage de l'encodeur compris) :
        // un peu plus d'une heure, et très loin des 0,5 s annoncées par l'en-tête.
        QVERIFY2(*m.duration > MediaTime(3600LL * 1000000) && *m.duration < MediaTime(4000LL * 1000000),
                 qPrintable(QString::number(m.duration->count())));
        qInfo("Une heure de MP3 : %.1f s annoncées par l'en-tête, %.3f s décomptées ; sondage des deux fichiers en %lld ms",
              announced.value().duration ? announced.value().duration->count() / 1e6 : -1.0, m.duration->count() / 1e6,
              static_cast<long long>(ms));
    }

    void destroyedWhileBusy()
    {
        // Destruction pendant un décompte : attend la fin du fichier en cours, ne plante pas, et
        // n'appelle plus l'écouteur.
        const QString longMp3 = file("heure.mp3"); // créé par le test précédent
        QVERIFY(QFile::exists(longMp3));
        bool called = false;
        {
            media::MediaProbeService s;
            s.setListener([&](const MediaFileInfo&) { called = true; });
            s.request(longMp3);
            QTest::qWait(20);
            s.setListener(nullptr);
        }
        QVERIFY(!called);
    }
};

QTEST_GUILESS_MAIN(TstMediaLibrary)
#include "tst_medialibrary.moc"
