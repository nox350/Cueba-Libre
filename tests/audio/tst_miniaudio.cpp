#include "TestAudioFiles.h"
#include "audio/AudioEngine.h"
#include "audio/MiniaudioBackend.h"

#include <QTemporaryDir>
#include <QtTest>

#include <atomic>

using namespace cueba;
using namespace cueba::audio;

// Backend miniaudio (Windows, macOS), exercé partout avec le périphérique « null » de miniaudio :
// cette cible de test (cueba_audio_miniaudio_test) est la seule où il existe ; l'application ne
// le contient pas. Le « null » a une vraie cadence (fil et horloge réels) mais ne joue rien : il
// prouve le code du backend et du moteur, pas le son sur une vraie carte (procédures réelles).
class TstMiniaudio : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    struct CountingRenderer final : IRenderer {
        std::atomic<std::uint64_t> calls{0};
        std::atomic<std::uint64_t> frames{0};
        std::atomic<std::uint32_t> largest{0};
        void render(float* out, std::uint32_t n) noexcept override
        {
            for (std::uint32_t i = 0; i < n * 2; ++i)
                out[i] = 0.0f;
            calls.fetch_add(1, std::memory_order_relaxed);
            frames.fetch_add(n, std::memory_order_relaxed);
            if (n > largest.load(std::memory_order_relaxed))
                largest.store(n, std::memory_order_relaxed);
        }
    };

    static std::unique_ptr<MiniaudioBackend> backend()
    {
        auto created = MiniaudioBackend::create();
        if (!created.ok())
            qFatal("%s", qPrintable(created.error().message));
        return std::move(created).value();
    }

private slots:
    void enumerationComesFromTheSystem()
    {
        auto b = backend();
        QCOMPARE(b->name(), QStringLiteral("null"));
        const auto list = b->devices();
        QVERIFY(!list.empty());
        for (const auto& d : list) {
            QVERIFY(!d.persistentId.isEmpty());
            QVERIFY(!d.name.isEmpty());
            QCOMPARE(d.backend, QStringLiteral("null"));
            QVERIFY(d.maxOutputChannels >= 1);
            QVERIFY(d.connected);
        }
        QVERIFY(b->takeDeviceEvents().empty()); // les sorties présentes au départ ne sont pas des apparitions
    }

    void openRendersInItsOwnThreadAndCloses()
    {
        auto b = backend();
        const QString id = b->devices().front().persistentId;
        CountingRenderer r;
        auto opened = b->openOutput({id, 2, 48000, 256}, &r);
        QVERIFY2(opened.ok(), opened.ok() ? "" : qPrintable(opened.error().message));
        const int h = opened.value();
        QTRY_VERIFY_WITH_TIMEOUT(r.calls.load() > 10, 3000);
        QTRY_COMPARE_WITH_TIMEOUT(b->status(h).state, StreamState::Running, 3000);
        QVERIFY(b->status(h).dataThread != 0);
        QVERIFY(r.largest.load() <= 8192);
        // Cadence réelle : environ 48 000 trames par seconde (large tolérance, machine partagée).
        const std::uint64_t before = r.frames.load();
        QTest::qWait(500);
        const std::uint64_t got = r.frames.load() - before;
        qInfo("Trames rendues en 500 ms : %llu", static_cast<unsigned long long>(got));
        QVERIFY2(got > 12000 && got < 48000, qPrintable(QString::number(got)));
        b->closeOutput(h);
        const std::uint64_t after = r.calls.load();
        QTest::qWait(100);
        QCOMPARE(r.calls.load(), after); // plus aucun rappel après la fermeture
        QCOMPARE(b->status(h).state, StreamState::Error);
        QCOMPARE(b->status(h).error, QStringLiteral("Flux inconnu."));
    }

    void refusesAbsentOutputAndInvalidConfiguration()
    {
        auto b = backend();
        CountingRenderer r;
        auto absent = b->openOutput({QStringLiteral("sortie-inexistante"), 2, 48000, 256}, &r);
        QVERIFY(!absent.ok());
        QCOMPARE(absent.error().code, ErrorCode::NotFound);
        QCOMPARE(absent.error().message, QStringLiteral("Sortie « sortie-inexistante » absente."));
        const QString id = b->devices().front().persistentId;
        QCOMPARE(b->openOutput({id, 0, 48000, 256}, &r).error().code, ErrorCode::InvalidArgument);
        QCOMPARE(b->openOutput({id, 2, 48000, 256}, nullptr).error().code, ErrorCode::InvalidArgument);
        QCOMPARE(r.calls.load(), std::uint64_t(0));
    }

    void engineDecodesMixesAndEndsThroughThisBackend()
    {
        // Chaîne complète du moteur audio (décodage FFmpeg, mixeur, sortie miniaudio) : le son
        // réellement remis au backend est mesuré par les vumètres, puis la cue finit d'elle-même.
        auto b = backend();
        const QString id = b->devices().front().persistentId;
        SteadyClock clock;
        AudioEngine engine(std::move(b), clock);
        QVERIFY(engine.applyPatch({{AudioOutputId{QStringLiteral("Principale")}, id, 0, 2, {}}}).ok());
        const QString tone = m_dir.filePath(QStringLiteral("t.wav"));
        QVERIFY(test::writeTones({tone, "wav", "pcm_f32le", 48000, 2, 24000, {440.0, 660.0}, 0.2}).isEmpty());
        AudioSourceSpec spec;
        spec.cue = CueId::generate();
        spec.media.absolutePath = tone;
        spec.output = AudioOutputId{QStringLiteral("Principale")};
        auto p = std::move(engine.createInstance(spec)).value();
        QVERIFY(p->start(clock.now()).ok());
        QTRY_COMPARE_WITH_TIMEOUT(p->snapshot().state, PlaybackState::Running, 3000);
        float peak = 0.0f;
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
                                     for (const auto& o : engine.takeMeters().outputs)
                                         if (o.deviceId == id && !o.channels.empty())
                                             peak = std::max(peak, o.channels[0].peak);
                                     return peak > 0.19f;
                                 }()),
                                 3000);
        QVERIFY2(peak < 0.21f, qPrintable(QString::number(peak)));
        QTRY_COMPARE_WITH_TIMEOUT(p->snapshot().state, PlaybackState::Ended, 5000); // 0,5 s de son
        QVERIFY(engine.outputStatus(id).has_value());
        QCOMPARE(engine.outputStatus(id)->state, StreamState::Running);
    }
};

QTEST_GUILESS_MAIN(TstMiniaudio)
#include "tst_miniaudio.moc"
