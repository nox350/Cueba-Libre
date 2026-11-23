#include "TestAudioFiles.h"
#include "audio/SourceReader.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QtTest>

using namespace cueba;
using namespace cueba::audio;
using cueba::test::ToneSpec;
using cueba::test::writeTones;

namespace {

// Amplitude d'une sinusoïde de fréquence f dans un canal d'un signal entrelacé (Goertzel).
double amplitude(const std::vector<float>& s, int channels, int channel, size_t first, size_t count, double f, int rate)
{
    const double coeff = 2.0 * std::cos(2.0 * M_PI * f / rate);
    double s1 = 0, s2 = 0;
    for (size_t i = 0; i < count; ++i) {
        const double s0 = s[(first + i) * size_t(channels) + size_t(channel)] + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return 2.0 * std::sqrt(std::max(s1 * s1 + s2 * s2 - coeff * s1 * s2, 0.0)) / double(count);
}

// Lit tout le fichier par SourceReader, par blocs de taille irrégulière.
std::vector<float> readAll(SourceReader& r, size_t limitFrames = 50'000'000)
{
    std::vector<float> all;
    std::vector<float> block(997 * size_t(std::max(r.channels(), 1)));
    size_t frames = 0;
    while (frames < limitFrames) {
        const size_t n = r.read(block.data(), std::min<size_t>(997, limitFrames - frames));
        if (n == 0)
            break;
        all.insert(all.end(), block.begin(), block.begin() + long(n) * r.channels());
        frames += n;
    }
    return all;
}

QString dataFile(const char* name) { return QStringLiteral(CUEBA_TEST_DATA_DIR "/") + QLatin1String(name); }

} // namespace

class TstAudioDecode : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString file(const char* name) const { return m_dir.filePath(QLatin1String(name)); }

private slots:
    void everyFormatDecodesExactly_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("format");
        QTest::addColumn<QString>("codec");
        QTest::addColumn<bool>("lossless");
        QTest::newRow("WAV 16 bits") << "a.wav" << "wav" << "pcm_s16le" << true;
        QTest::newRow("WAV 24 bits") << "b.wav" << "wav" << "pcm_s24le" << true;
        QTest::newRow("WAV 32 bits flottant") << "c.wav" << "wav" << "pcm_f32le" << true;
        QTest::newRow("AIFF") << "d.aiff" << "aiff" << "pcm_s16be" << true;
        QTest::newRow("FLAC") << "e.flac" << "flac" << "flac" << true;
        QTest::newRow("AAC (M4A)") << "f.m4a" << "ipod" << "aac" << false;
        QTest::newRow("Opus (Ogg)") << "g.opus" << "ogg" << "opus" << false;
        QTest::newRow("Vorbis (Ogg)") << "h.ogg" << "ogg" << "vorbis" << false;
    }
    void everyFormatDecodesExactly()
    {
        // N4 : chaque format est décodé ; durée réelle à ± 1 trame ; bonne fréquence sur chaque canal.
        QFETCH(QString, name);
        QFETCH(QString, format);
        QFETCH(QString, codec);
        QFETCH(bool, lossless);
        ToneSpec spec{file(name.toLatin1().constData()), nullptr, nullptr, 48000, 2, 48000, {440.0, 660.0}};
        const QByteArray f = format.toLatin1(), c = codec.toLatin1();
        spec.format = f.constData();
        spec.codec = c.constData();
        const QString err = writeTones(spec);
        QVERIFY2(err.isEmpty(), qPrintable(err));

        const auto info = probe(spec.path);
        QVERIFY2(info.ok(), info.ok() ? "" : qPrintable(info.error().message));
        QCOMPARE(info.value().sampleRate, 48000);
        QCOMPARE(info.value().channels, 2);
        // Noms des canaux : seulement si le fichier donne sa disposition (WAV « extensible », FLAC,
        // AAC, Opus…) ; un WAV 16 bits simple ou un AIFF n'en donne pas, et rien n'est inventé.
        if (!info.value().channelNames.isEmpty())
            QCOMPARE(info.value().channelNames, (QStringList{QStringLiteral("FL"), QStringLiteral("FR")}));

        const auto exact = countFrames(spec.path);
        QVERIFY(exact.ok());
        QVERIFY2(std::abs(exact.value() - 48000) <= 1, qPrintable(QStringLiteral("%1 trames").arg(exact.value())));
        // Durée exacte (étape 6a) : lue dans l'en-tête pour WAV, AIFF et FLAC, toujours égale au
        // décompte complet ; décompte complet pour les formats avec perte.
        const auto counted = exactFrameCount(spec.path);
        QVERIFY(counted.ok());
        QCOMPARE(counted.value().frames, exact.value());
        QCOMPARE(counted.value().sampleRate, 48000);
        QCOMPARE(counted.value().fromHeader, lossless);

        SourceReader r;
        QVERIFY(r.open(spec.path, 48000).ok());
        const std::vector<float> all = readAll(r);
        const long frames = long(all.size() / 2);
        QVERIFY2(std::abs(frames - 48000) <= 1, qPrintable(QStringLiteral("%1 trames lues").arg(frames)));
        QVERIFY(r.finished() && !r.error());
        const double left = amplitude(all, 2, 0, 4800, 38400, 440, 48000);
        const double right = amplitude(all, 2, 1, 4800, 38400, 660, 48000);
        const double cross = amplitude(all, 2, 0, 4800, 38400, 660, 48000);
        // Sans perte : amplitude exacte. Avec perte : la fréquence de chaque canal domine nettement ;
        // l'amplitude dépend de l'encodeur (l'encodeur natif « vorbis » de FFmpeg, expérimental, rend
        // environ 0,31 au lieu de 0,5), pas du décodeur.
        if (lossless) {
            QVERIFY2(std::abs(left - 0.5) < 1e-3, qPrintable(QString::number(left)));
            QVERIFY2(std::abs(right - 0.5) < 1e-3, qPrintable(QString::number(right)));
        } else {
            QVERIFY2(left > 0.25 && right > 0.25, qPrintable(QStringLiteral("%1 / %2").arg(left).arg(right)));
        }
        QVERIFY(cross < 0.01);
        qInfo("%s : probe %lld µs ; %lld trames décodées", qPrintable(name),
              static_cast<long long>(info.value().duration ? info.value().duration->count() : -1), static_cast<long long>(frames));
    }

    void mp3FromRepository()
    {
        // MP3 (aucun encodeur LGPL) : fichier de tests/data, 22 050 trames à 44,1 kHz, 1 kHz.
        const QString mp3 = dataFile("sine1k_44k1_stereo_0s5.mp3");
        const auto info = probe(mp3);
        QVERIFY(info.ok());
        QCOMPARE(info.value().codec, QStringLiteral("mp3float"));
        QCOMPARE(info.value().sampleRate, 44100);
        const auto exact = countFrames(mp3);
        QVERIFY(exact.ok());
        QVERIFY2(std::abs(exact.value() - 22050) <= 1, qPrintable(QString::number(exact.value())));
        SourceReader r;
        QVERIFY(r.open(mp3, 44100).ok());
        const auto all = readAll(r);
        QVERIFY2(std::abs(long(all.size() / 2) - 22050) <= 1, qPrintable(QString::number(all.size() / 2)));
        // Amplitude du fichier : 0,084 (crête −21,5 dBFS mesurée par « ffmpeg -af astats » : le
        // générateur « sine » produit 1/8, puis le passage en stéréo l'abaisse d'environ 3 dB).
        QVERIFY(std::abs(amplitude(all, 2, 0, 2205, 17640, 1000, 44100) - 0.084) < 0.005);
    }

    void resamplesToDeviceRate()
    {
        // 44,1 kHz → 48 kHz : durée conservée (± 1 trame), fréquence conservée.
        ToneSpec spec{file("r.wav"), "wav", "pcm_s16le", 44100, 2, 44100, {1000.0, 3000.0}};
        QVERIFY(writeTones(spec).isEmpty());
        SourceReader r;
        QVERIFY(r.open(spec.path, 48000).ok());
        QCOMPARE(r.outputRate(), 48000);
        const auto all = readAll(r);
        QVERIFY2(std::abs(long(all.size() / 2) - 48000) <= 1, qPrintable(QString::number(all.size() / 2)));
        QVERIFY(std::abs(amplitude(all, 2, 0, 4800, 38400, 1000, 48000) - 0.5) < 0.01);
        QVERIFY(std::abs(amplitude(all, 2, 1, 4800, 38400, 3000, 48000) - 0.5) < 0.01);
    }

    void channelCounts_data()
    {
        QTest::addColumn<int>("channels");
        QTest::addColumn<QString>("format");
        QTest::addColumn<QString>("codec");
        for (int ch : {1, 6, 8}) {
            QTest::newRow(qPrintable(QStringLiteral("WAV %1 canaux").arg(ch))) << ch << "wav" << "pcm_s16le";
            QTest::newRow(qPrintable(QStringLiteral("FLAC %1 canaux").arg(ch))) << ch << "flac" << "flac";
        }
    }
    void channelCounts()
    {
        QFETCH(int, channels);
        QFETCH(QString, format);
        QFETCH(QString, codec);
        std::vector<double> freqs;
        for (int c = 0; c < channels; ++c)
            freqs.push_back(500.0 + 250.0 * c);
        const QByteArray f = format.toLatin1(), cd = codec.toLatin1();
        ToneSpec spec{file(qPrintable(QStringLiteral("ch%1.%2").arg(channels).arg(format))), f.constData(), cd.constData(),
                      48000, channels, 24000, freqs, 0.3};
        QVERIFY(writeTones(spec).isEmpty());
        SourceReader r;
        const auto info = r.open(spec.path, 48000);
        QVERIFY(info.ok());
        QCOMPARE(info.value().channels, channels);
        QCOMPARE(r.channels(), channels);
        const auto all = readAll(r);
        QCOMPARE(long(all.size()) / channels, 24000L);
        for (int c = 0; c < channels; ++c) // chaque canal porte sa propre fréquence, intacte
            QVERIFY2(std::abs(amplitude(all, channels, c, 2400, 19200, freqs[size_t(c)], 48000) - 0.3) < 2e-3,
                     qPrintable(QString::number(c)));
    }

    void regionLoopsAndSeam()
    {
        // Zone [0,25 s ; 0,75 s[ : 24 000 trames exactes ; 3 boucles : 72 000 ; jonction continue.
        ToneSpec spec{file("loop.wav"), "wav", "pcm_f32le", 48000, 1, 48000, {1000.0}, 0.5};
        QVERIFY(writeTones(spec).isEmpty());
        SourceReader r;
        QVERIFY(r.open(spec.path, 48000).ok());
        r.setRegion(MediaTime(250000), MediaTime(750000), 1);
        QCOMPARE(long(readAll(r).size()), 24000L);

        SourceReader l;
        QVERIFY(l.open(spec.path, 48000).ok());
        l.setRegion(MediaTime(250000), MediaTime(750000), 3);
        const auto looped = readAll(l);
        QCOMPARE(long(looped.size()), 72000L);
        QCOMPARE(l.loopIndex(), 2);
        // 1 000 Hz × 0,5 s = 500 périodes entières : la jonction ne doit créer aucun saut.
        const double maxStep = 0.5 * 2.0 * M_PI * 1000.0 / 48000.0 * 1.01;
        double worst = 0;
        for (size_t i = 1; i < looped.size(); ++i)
            worst = std::max(worst, double(std::fabs(looped[i] - looped[i - 1])));
        QVERIFY2(worst <= maxStep, qPrintable(QStringLiteral("saut %1 > %2").arg(worst).arg(maxStep)));
        // Valeur à la jonction = début de zone.
        QVERIFY(std::fabs(looped[24000] - looped[0]) < 1e-6f);

        // Boucle infinie : jamais finie.
        SourceReader inf;
        QVERIFY(inf.open(spec.path, 48000).ok());
        inf.setRegion(MediaTime(0), MediaTime(100000), 0);
        const auto many = readAll(inf, 200000);
        QCOMPARE(long(many.size()), 200000L);
        QVERIFY(!inf.finished());
    }

    void exactFrameCountOfMp3IsDecoded()
    {
        const QString mp3 = dataFile("sine1k_44k1_stereo_0s5.mp3");
        const auto counted = exactFrameCount(mp3);
        QVERIFY(counted.ok());
        QVERIFY(!counted.value().fromHeader); // l'en-tête d'un MP3 n'est qu'une estimation
        QCOMPARE(counted.value().frames, countFrames(mp3).value());
        QCOMPARE(counted.value().sampleRate, 44100);
        QVERIFY(!exactFrameCount(file("absent.wav")).ok());
    }

    void measurePeakOfAFile()
    {
        // Mesure à la demande (CUEBA_PEAK_FILE=<chemin>) : crête décodée réelle d'un fichier, en
        // dBFS, à sa fréquence d'origine et après conversion à 48 kHz (ce que reçoit le mixeur).
        // Sert à prouver une observation sur les vumètres (P3-3).
        const QString path = qEnvironmentVariable("CUEBA_PEAK_FILE");
        if (path.isEmpty())
            QSKIP("Mesure non demandée (CUEBA_PEAK_FILE=<fichier> pour l'exécuter)");
        const auto info = probe(path);
        QVERIFY2(info.ok(), info.ok() ? "" : qPrintable(info.error().message));
        for (int rate : {info.value().sampleRate, 48000}) {
            SourceReader r;
            QVERIFY(r.open(path, rate).ok());
            const std::vector<float> all = readAll(r, 100'000'000);
            float peak = 0.0f;
            long over = 0;
            const int ch = r.channels();
            QStringList moments; // secondes où la crête dépasse 0 dBFS (une par seconde au plus)
            for (size_t i = 0; i < all.size(); ++i) {
                const float x = std::abs(all[i]);
                peak = std::max(peak, x);
                if (x > 1.0f) {
                    ++over;
                    const QString at = QString::number(double(i / size_t(ch)) / rate, 'f', 0);
                    if (!moments.contains(at))
                        moments << at;
                }
            }
            qInfo("  dépassements vers : %s s", qPrintable(moments.join(QStringLiteral(", "))));
            qInfo("%s à %d Hz : crête %.4f (%+.2f dBFS), %ld échantillons au-delà de 0 dBFS sur %zu",
                  qPrintable(QFileInfo(path).fileName()), rate, double(peak), 20.0 * std::log10(double(peak)), over,
                  all.size());
        }
    }

    void passStartsAreExact()
    {
        // Début de chaque passe en trames de sortie : exact sans rééchantillonnage, à quelques
        // trames près avec (44,1 → 48 kHz) ; après un positionnement, négatif de la position.
        ToneSpec spec{file("passes.wav"), "wav", "pcm_s16le", 48000, 2, 4800, {440.0, 660.0}, 0.3};
        QVERIFY(writeTones(spec).isEmpty());
        SourceReader r;
        QVERIFY(r.open(spec.path, 48000).ok());
        r.setRegion(MediaTime(0), std::nullopt, 0);
        (void)readAll(r, 20000);
        const auto& starts = r.passStarts();
        QVERIFY(starts.size() >= 4);
        for (const auto& [pass, start] : starts)
            QCOMPARE(start, std::int64_t(pass) * 4800);
        QVERIFY(r.seek(MediaTime(25000)).ok()); // 1 200 trames dans la passe en cours
        QCOMPARE(r.passStarts().size(), size_t(1));
        QCOMPARE(r.passStarts().front().first, r.loopIndex());
        QCOMPARE(r.passStarts().front().second, std::int64_t(-1200));

        SourceReader mp3; // 0,5 s à 44,1 kHz
        QVERIFY(mp3.open(dataFile("sine1k_44k1_stereo_0s5.mp3"), 48000).ok());
        mp3.setRegion(MediaTime(0), std::nullopt, 0);
        const auto frames = countFrames(dataFile("sine1k_44k1_stereo_0s5.mp3"));
        QVERIFY(frames.ok());
        (void)readAll(mp3, 100000);
        const double length = double(frames.value()) * 48000.0 / 44100.0;
        for (const auto& [pass, start] : mp3.passStarts()) {
            const double error = std::abs(double(start) - pass * length);
            QVERIFY2(error <= 64, qPrintable(QStringLiteral("passe %1 : écart %2 trames").arg(pass).arg(error)));
        }
    }

    void infiniteLoopOverWholeFile()
    {
        // Boucle infinie sur le fichier entier (sans fin de zone) : WAV et MP3. Constat de P3-1 :
        // une cue réglée à l'infini s'est terminée au bout de la durée du fichier.
        ToneSpec spec{file("whole.wav"), "wav", "pcm_s16le", 48000, 2, 4800, {440.0, 660.0}, 0.3};
        QVERIFY(writeTones(spec).isEmpty());
        for (const QString& path : {spec.path, dataFile("sine1k_44k1_stereo_0s5.mp3")}) {
            SourceReader r;
            QVERIFY(r.open(path, 48000).ok());
            r.setRegion(MediaTime(0), std::nullopt, 0);
            const auto all = readAll(r, 200000); // plus de 4 fois la durée du fichier
            QVERIFY2(long(all.size() / 2) == 200000, qPrintable(QStringLiteral("%1 : %2 trames").arg(path).arg(all.size() / 2)));
            QVERIFY2(!r.finished(), qPrintable(path));
            QVERIFY(r.loopIndex() >= 3);
        }
    }

    void seekIsSampleExact()
    {
        ToneSpec spec{file("seek.wav"), "wav", "pcm_f32le", 48000, 1, 48000, {1234.0}, 0.5};
        QVERIFY(writeTones(spec).isEmpty());
        SourceReader full;
        QVERIFY(full.open(spec.path, 48000).ok());
        const auto all = readAll(full);
        SourceReader r;
        QVERIFY(r.open(spec.path, 48000).ok());
        QVERIFY(r.seek(MediaTime(500000)).ok());
        float first[8];
        QCOMPARE(r.read(first, 8), size_t(8));
        for (int i = 0; i < 8; ++i)
            QCOMPARE(first[i], all[size_t(24000 + i)]);
    }

    void errorsAreClearAndInFrench()
    {
        auto missing = probe(file("absent.wav"));
        QVERIFY(!missing.ok());
        QCOMPARE(missing.error().code, ErrorCode::IoError);
        QVERIFY(missing.error().message.startsWith(QStringLiteral("Lecture de « ")));
        QFile text(file("texte.wav"));
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("ceci n'est pas un fichier audio");
        text.close();
        SourceReader r;
        QVERIFY(!r.open(text.fileName(), 48000).ok());
    }

    void userFileIfPresent()
    {
        // Fichier réel de l'utilisateur, hors dépôt : seulement s'il existe sur cette machine.
        const QString wozzie = QDir::homePath() + QStringLiteral("/Documents/Coding/Wozzie.mp3");
        if (!QFile::exists(wozzie))
            QSKIP("Wozzie.mp3 absent de cette machine");
        const auto info = probe(wozzie);
        QVERIFY(info.ok());
        const auto exact = countFrames(wozzie);
        QVERIFY(exact.ok());
        SourceReader r;
        QVERIFY(r.open(wozzie, 48000).ok());
        const auto all = readAll(r);
        const double seconds = double(exact.value()) / info.value().sampleRate;
        QVERIFY(std::abs(double(all.size()) / info.value().channels / 48000.0 - seconds) < 2.0 / 48000.0);
        qInfo("Wozzie.mp3 : %s, %d Hz, %d canaux, %lld trames exactes (%.3f s) ; durée du conteneur %.3f s",
              qPrintable(info.value().codec), info.value().sampleRate, info.value().channels,
              static_cast<long long>(exact.value()), seconds,
              info.value().duration ? info.value().duration->count() / 1e6 : -1.0);
    }
};

QTEST_GUILESS_MAIN(TstAudioDecode)
#include "tst_audiodecode.moc"
