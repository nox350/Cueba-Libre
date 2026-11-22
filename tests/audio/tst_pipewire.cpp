#include "TestAudioFiles.h"
#include "audio/AudioEngine.h"
#include "audio/PipeWireBackend.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace cueba;
using namespace cueba::audio;

// Intégration avec le vrai serveur PipeWire de la session (critère N7), sans son : la sortie est
// un périphérique virtuel créé puis retiré par le test (pactl). Ne s'exécute que si
// CUEBA_TEST_PIPEWIRE=1 : ctest ne touche jamais à la session audio sans qu'on le demande.
class TstPipeWire : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_module;
    static constexpr const char* kSink = "cueba_test_engine";

    static QString pactl(const QStringList& args)
    {
        QProcess p;
        p.start(QStringLiteral("pactl"), args);
        p.waitForFinished(10000);
        return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    }
    void addSink()
    {
        m_module = pactl({QStringLiteral("load-module"), QStringLiteral("module-null-sink"),
                          QStringLiteral("sink_name=%1").arg(QLatin1String(kSink)), QStringLiteral("channels=2"),
                          QStringLiteral("sink_properties=device.description=Cueba-Test-Moteur")});
    }
    void removeSink()
    {
        if (!m_module.isEmpty())
            pactl({QStringLiteral("unload-module"), m_module});
        m_module.clear();
    }

private slots:
    void initTestCase()
    {
        if (qgetenv("CUEBA_TEST_PIPEWIRE") != "1")
            QSKIP("Intégration PipeWire non demandée (CUEBA_TEST_PIPEWIRE=1 pour l'exécuter)");
    }
    void cleanupTestCase() { removeSink(); }

    void enumeratePlayLoseAndComeBack()
    {
        addSink();
        QVERIFY2(!m_module.isEmpty(), "pactl load-module a échoué");
        auto created = PipeWireBackend::create();
        QVERIFY2(created.ok(), created.ok() ? "" : qPrintable(created.error().message));
        auto backend = std::move(created).value();
        // Énumération réelle : la sortie virtuelle y est, avec ses canaux.
        bool found = false;
        for (const auto& d : backend->devices())
            if (d.persistentId == QLatin1String(kSink)) {
                found = true;
                QCOMPARE(d.backend, QStringLiteral("pipewire"));
                QCOMPARE(d.maxOutputChannels, 2);
                QCOMPARE(d.name, QStringLiteral("Cueba-Test-Moteur"));
            }
        QVERIFY(found);

        SteadyClock clock;
        AudioEngine engine(std::move(backend), clock);
        QVERIFY(engine.applyPatch({{AudioOutputId{QStringLiteral("Principale")}, QLatin1String(kSink), 0, 2}}).ok());
        const QString tone = m_dir.filePath(QStringLiteral("t.wav"));
        QVERIFY(test::writeTones({tone, "wav", "pcm_f32le", 48000, 2, 48000, {440.0, 660.0}, 0.2}).isEmpty());
        AudioSourceSpec spec;
        spec.cue = CueId::generate();
        spec.media.absolutePath = tone;
        spec.loop.count = 0;
        auto p = std::move(engine.createInstance(spec)).value();
        QVERIFY(p->start(clock.now()).ok());
        QTRY_COMPARE_WITH_TIMEOUT(p->snapshot().state, PlaybackState::Running, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(p->snapshot().position > MediaTime(200000), 3000);

        // K21 : priorité temps réel obtenue par la demande à rtkit.
        QTRY_VERIFY_WITH_TIMEOUT(engine.outputStatus(QLatin1String(kSink))->scheduling.startsWith(QStringLiteral("SCHED_RR")),
                                 3000);
        qInfo("Ordonnancement du thread temps réel : %s",
              qPrintable(engine.outputStatus(QLatin1String(kSink))->scheduling));

        // Perte de la sortie : la cue passe en erreur, avec un message en français.
        QElapsedTimer t;
        t.start();
        removeSink();
        QTRY_COMPARE_WITH_TIMEOUT(p->snapshot().state, PlaybackState::Error, 2000);
        qInfo("Perte signalée à la cue en %lld ms", static_cast<long long>(t.elapsed()));
        QVERIFY(p->snapshot().error->message.contains(QStringLiteral("perdue")));

        // Retour : rouverte (mixeur neuf) ; la cue ne repart pas ; une nouvelle cue joue.
        addSink();
        t.restart();
        QTRY_VERIFY_WITH_TIMEOUT(engine.outputStatus(QLatin1String(kSink)) &&
                                     engine.outputStatus(QLatin1String(kSink))->state == StreamState::Running,
                                 3000);
        qInfo("Sortie rouverte en %lld ms", static_cast<long long>(t.elapsed()));
        QCOMPARE(p->snapshot().state, PlaybackState::Error);
        auto again = std::move(engine.createInstance(spec)).value();
        QVERIFY(again->start(clock.now()).ok());
        QTRY_COMPARE_WITH_TIMEOUT(again->snapshot().state, PlaybackState::Running, 3000);
        again->stop(StopMode::Immediate, Duration(0));
        QTRY_COMPARE_WITH_TIMEOUT(again->snapshot().state, PlaybackState::Stopped, 2000);
    }
};

QTEST_GUILESS_MAIN(TstPipeWire)
#include "tst_pipewire.moc"
