#include "TestAudioFiles.h"
#include "audio/SourceReader.h"
#include "media_library/MediaProbeService.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <map>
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
        const auto done = [&](const QString& path) { return s.cached(path) && !s.cached(path)->durationPending; };
        QTRY_VERIFY(done(wav) && done(mp3()) && done(file("absent.wav")) && done(text));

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

    void kindRecognisedByContentNotExtension()
    {
        // Étape 7 (décision C) : genre reconnu par le contenu. MP4 audio seul : audio ; MP4 avec
        // vraie vidéo (avec ou sans son) : vidéo ; MP3 avec pochette : audio (pochette ignorée) ;
        // texte nommé « .mp3 » : illisible ; dossier : refusé ; examen toujours répondu.
        const QString audioMp4 = file("audio seul.mp4");
        QVERIFY(writeTones({audioMp4, "mp4", "aac", 48000, 2, 48000, {440.0, 660.0}, 0.3}).isEmpty());
        const QString videoMp4 = file("film.mp4");
        QVERIFY2(writeVideo(videoMp4, "mp4", true).isEmpty(), qPrintable(writeVideo(videoMp4, "mp4", true)));
        const QString silentVideo = file("film muet.mp4");
        QVERIFY(writeVideo(silentVideo, "mp4", false).isEmpty());
        const QString cover = file("avec pochette.mp3");
        QVERIFY2(writeMp3WithCover(mp3(), cover).isEmpty(), qPrintable(writeMp3WithCover(mp3(), cover)));
        const QString fake = file("faux son.mp3");
        {
            QFile f(fake);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("Ceci est un texte, pas un MP3.\n");
        }
        const QString folder = file("un dossier.wav");
        QVERIFY(QDir().mkpath(folder));
        // Contrôle direct des flux (FFmpeg) : la pochette est bien une image attachée.
        const auto streams = audio::probeStreams(cover);
        QVERIFY(streams.ok());
        QVERIFY(streams.value().hasAudio && streams.value().hasCoverArt && !streams.value().hasVideo);
        // Et le son se décode comme l'original (la pochette ne gêne pas la lecture).
        QCOMPARE(audio::countFrames(cover).value(), audio::countFrames(mp3()).value());

        media::MediaProbeService s;
        std::mutex m;
        std::map<QString, MediaFileInfo> got;
        for (const QString& p : {audioMp4, videoMp4, silentVideo, cover, fake, folder, file("absent.flac")})
            s.inspect(p, [&](const MediaFileInfo& i) {
                std::lock_guard lock(m);
                got[i.path] = i;
            });
        QTRY_VERIFY_WITH_TIMEOUT(([&] { std::lock_guard lock(m); return got.size() == 7; }()), 10000);
        std::lock_guard lock(m);
        QCOMPARE(got[audioMp4].kind, MediaFileInfo::Kind::Audio);
        QCOMPARE(got[audioMp4].status, MediaFileInfo::Status::Ready);
        QCOMPARE(got[videoMp4].kind, MediaFileInfo::Kind::Video);
        QCOMPARE(got[silentVideo].kind, MediaFileInfo::Kind::Video);
        QCOMPARE(got[cover].kind, MediaFileInfo::Kind::Audio);
        QVERIFY(got[cover].hasCoverArt);
        QCOMPARE(got[fake].status, MediaFileInfo::Status::Unreadable);
        QCOMPARE(got[fake].error, QStringLiteral("« faux son.mp3 » n'est pas un fichier audio ou vidéo lisible (contenu non reconnu)."));
        QCOMPARE(got[folder].status, MediaFileInfo::Status::Unreadable);
        QVERIFY(got[folder].error.contains(QStringLiteral("est un dossier")));
        QCOMPARE(got[file("absent.flac")].status, MediaFileInfo::Status::Missing);
        // Fichier déjà connu et inchangé : l'examen répond quand même.
        std::atomic<bool> again{false};
        s.inspect(audioMp4, [&](const MediaFileInfo& i) { again = i.kind == MediaFileInfo::Kind::Audio; });
        QTRY_VERIFY(again);
    }

    void findFilesByNameInSubfolders()
    {
        // Reliaison (étape 7.4) : recherche par nom dans un dossier et ses sous-dossiers ; un nom
        // trouvé plusieurs fois rend tous ses chemins ; dans le fil de sondage.
        const QString base = file("recherche");
        QVERIFY(QDir().mkpath(base + QStringLiteral("/a/b")) && QDir().mkpath(base + QStringLiteral("/c")));
        for (const QString& f : {base + QStringLiteral("/a/pluie.wav"), base + QStringLiteral("/a/b/forêt d'été.wav"),
                                 base + QStringLiteral("/c/pluie.wav"), base + QStringLiteral("/c/autre.wav")}) {
            QFile x(f);
            QVERIFY(x.open(QIODevice::WriteOnly));
        }
        media::MediaProbeService s;
        std::atomic<bool> done{false};
        std::map<QString, QStringList> found;
        s.findFiles(base, {QStringLiteral("pluie.wav"), QStringLiteral("forêt d'été.wav"), QStringLiteral("absent.wav")},
                    [&](std::map<QString, QStringList> r) {
                        found = std::move(r);
                        done = true;
                    });
        QTRY_VERIFY(done);
        QCOMPARE(found[QStringLiteral("pluie.wav")],
                 (QStringList{base + QStringLiteral("/a/pluie.wav"), base + QStringLiteral("/c/pluie.wav")}));
        QCOMPARE(found[QStringLiteral("forêt d'été.wav")], QStringList{base + QStringLiteral("/a/b/forêt d'été.wav")});
        QVERIFY(!found.count(QStringLiteral("absent.wav")));
        QVERIFY(!found.count(QStringLiteral("autre.wav")));
    }

    void readableExtensionsComeFromOurFfmpeg()
    {
        // Filtre de « Choisir… » (étape 7.5) : extensions des démultiplexeurs de notre FFmpeg,
        // sans les images fixes ; rien de codé en dur.
        media::MediaProbeService s;
        const QStringList e = s.readableExtensions();
        for (const char* wanted : {"wav", "mp3", "flac", "aiff", "ogg", "opus", "m4a", "mp4"})
            QVERIFY2(e.contains(QLatin1String(wanted)), wanted);
        for (const char* image : {"png", "jpg", "jpeg", "bmp"})
            QVERIFY2(!e.contains(QLatin1String(image)), image);
        QStringList sorted = e;
        sorted.removeDuplicates();
        sorted.sort();
        QCOMPARE(e, sorted);
        qInfo("%lld extensions lisibles", static_cast<long long>(e.size()));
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
        // Le décompte est encore en cours : au plus l'en-tête est connu, sans durée inventée.
        if (const auto early = s.cached(longMp3))
            QVERIFY(early->durationPending && !early->duration);
        QTRY_VERIFY_WITH_TIMEOUT(s.cached(longMp3) && !s.cached(longMp3)->durationPending && s.cached(wav), 120000);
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
        // L'en-tête est annoncé tout de suite (étape 7) ; ce qui compte : après setListener(nul),
        // plus aucun appel, même quand le décompte en cours se termine.
        std::atomic<bool> cleared{false}, calledAfterClear{false};
        bool inspected = false;
        {
            media::MediaProbeService s;
            s.setListener([&](const MediaFileInfo&) {
                if (cleared)
                    calledAfterClear = true;
            });
            s.request(longMp3);
            s.inspect(longMp3, [&](const MediaFileInfo&) { inspected = true; }); // en attente : abandonné
            QTest::qWait(20);
            s.setListener(nullptr);
            cleared = true;
        }
        QVERIFY(!calledAfterClear);
        Q_UNUSED(inspected); // selon le moment, l'examen a pu répondre ou être abandonné : jamais après destruction
    }
};

QTEST_GUILESS_MAIN(TstMediaLibrary)
#include "tst_medialibrary.moc"
