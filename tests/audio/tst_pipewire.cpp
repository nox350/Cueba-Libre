#include "TestAudioFiles.h"
#include "audio/AudioEngine.h"
#include "audio/PipeWireBackend.h"
#include "engine/EngineHost.h"
#include "model/BuiltinCueTypes.h"
#include "support/ModelHelpers.h"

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
        // K31 (étape 8.c) : chaque sortie ALSA réelle donne sa carte physique (« device.name » de
        // la carte PipeWire) ; la sortie virtuelle n'en a pas (aucune carte).
        for (const auto& d : backend->devices()) {
            if (d.persistentId.startsWith(QLatin1String("alsa_output.")))
                QVERIFY2(d.card.startsWith(QLatin1String("alsa_card.")), qPrintable(d.persistentId + QStringLiteral(" → ") + d.card));
            if (d.persistentId == QLatin1String(kSink))
                QVERIFY(d.card.isEmpty());
            qInfo().noquote() << "Sortie" << d.persistentId << "carte" << (d.card.isEmpty() ? QStringLiteral("(aucune)") : d.card);
        }

        SteadyClock clock;
        AudioEngine engine(std::move(backend), clock);
        QVERIFY(engine.applyPatch({{AudioOutputId{QStringLiteral("Principale")}, QLatin1String(kSink), 0, 2, {}}}).ok());
        const QString tone = m_dir.filePath(QStringLiteral("t.wav"));
        QVERIFY(test::writeTones({tone, "wav", "pcm_f32le", 48000, 2, 48000, {440.0, 660.0}, 0.2}).isEmpty());
        AudioSourceSpec spec;
        spec.cue = CueId::generate();
        spec.media.absolutePath = tone;
        spec.loop.count = 0;
        spec.output = AudioOutputId{QStringLiteral("Principale")}; // toujours explicite (6c : aucun repli)
        auto p = std::move(engine.createInstance(spec)).value();
        QVERIFY(p->start(clock.now()).ok());
        QTRY_COMPARE_WITH_TIMEOUT(p->snapshot().state, PlaybackState::Running, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(p->snapshot().position > MediaTime(200000), 3000);

        // Vumètres (étape 6a) : crête réelle du son joué (amplitude 0,2 → −14 dBFS), par canal.
        float outPeak = 0.0f, cuePeak = 0.0f;
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
                                     const AudioMeters m = engine.takeMeters();
                                     for (const auto& o : m.outputs)
                                         if (o.deviceId == QLatin1String(kSink) && !o.channels.empty())
                                             outPeak = std::max(outPeak, o.channels[0].peak);
                                     for (const auto& c : m.cues)
                                         cuePeak = std::max(cuePeak, c.meter.peak);
                                     return outPeak > 0.19f && cuePeak > 0.19f;
                                 }()),
                                 3000);
        QVERIFY2(outPeak < 0.21f && cuePeak < 0.21f, qPrintable(QStringLiteral("%1 %2").arg(outPeak).arg(cuePeak)));

        // Synchronisation entre cartes : PipeWire annonce le retard de la sortie (valeur du système).
        std::optional<Duration> latency;
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
                                     for (const auto& d : engine.diagnostics().devices)
                                         if (d.persistentId == QLatin1String(kSink))
                                             latency = d.reportedLatency;
                                     return latency.has_value();
                                 }()),
                                 3000);
        // Sortie virtuelle : aucune carte derrière, PipeWire annonce 0 (5,33 et 8 ms relevés sur les
        // vraies cartes de la machine de développement, le 2026-12-13).
        qInfo().noquote() << "Retard annoncé par PipeWire :" << double(latency->count()) / 1000.0 << "ms";
        QVERIFY2(latency->count() >= 0 && latency->count() < 500000, qPrintable(QString::number(latency->count())));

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
        // Nom lisible (description du nœud), en français, sans le texte brut de PipeWire (P3-1).
        QCOMPARE(p->snapshot().error->message, QStringLiteral("Sortie « Cueba-Test-Moteur » perdue (débranchée ou retirée)."));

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

    void cueChainPlaysToTheEnd()
    {
        // Chaîne complète, sans son : moteur de cues (thread dédié) → exécuteur Audio → moteur
        // audio → PipeWire. Une cue Audio de 0,3 s en Auto-Follow vers un Mémo : la fin réelle de
        // la lecture lance la suivante.
        removeSink();
        addSink();
        auto backend = std::move(PipeWireBackend::create()).value();
        auto clock = std::make_shared<SteadyClock>();
        auto audio = std::make_shared<AudioEngine>(std::move(backend), *clock);
        QVERIFY(audio->applyPatch({{AudioOutputId{QStringLiteral("Principale")}, QLatin1String(kSink), 0, 2, {}}}).ok());
        const QString tone = m_dir.filePath(QStringLiteral("court.wav"));
        QVERIFY(test::writeTones({tone, "wav", "pcm_f32le", 48000, 2, 14400, {440.0, 660.0}, 0.2}).isEmpty());

        auto types = createBuiltinCueTypeRegistry();
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        // Sortie logique du projet (6c), reliée par son identifiant.
        const AudioOutputDef out{AudioOutputDefId::generate(), QStringLiteral("Principale"), 2};
        QVERIFY(b.addAudioOutput(out).ok());
        QVERIFY(audio->applyPatch({{AudioOutputId{out.id.toString()}, QLatin1String(kSink), 0, 2, {}}}).ok());
        Cue a = test::makeCue(*types, cuetype::Audio, "1");
        a.paramsAs<AudioParams>()->output = out.id;
        a.media = MediaRef{tone, std::nullopt, std::nullopt};
        a.continueMode = ContinueMode::AutoFollow;
        const CueId audioCue = test::addCue(b, std::move(a), ContainerRef::list(list));
        const CueId memo = test::addCue(b, test::makeCue(*types, cuetype::Memo, "2"), ContainerRef::list(list));

        EngineHost host(createBuiltinExecutorRegistry(audio), clock);
        std::vector<EngineEvent> events;
        connect(&host, &EngineHost::eventOccurred, this, [&](const EngineEvent& e) { events.push_back(e); });
        host.setProject(std::make_shared<const Project>(std::move(b).build()));
        QElapsedTimer t;
        t.start();
        host.start(audioCue);
        const auto has = [&](EngineEvent::Type type, CueId cue) {
            return std::any_of(events.begin(), events.end(), [&](const EngineEvent& e) { return e.type == type && e.cue == cue; });
        };
        QTRY_VERIFY_WITH_TIMEOUT(has(EngineEvent::Type::Finished, audioCue), 3000);
        const qint64 ms = t.elapsed();
        QTRY_VERIFY_WITH_TIMEOUT(has(EngineEvent::Type::Started, memo), 1000);
        qInfo("Cue Audio de 300 ms terminée après %lld ms (chargement, lecture, relevé compris)", static_cast<long long>(ms));
        QVERIFY2(ms >= 300 && ms < 1000, qPrintable(QString::number(ms)));
        QVERIFY(!has(EngineEvent::Type::Error, audioCue));
    }
};

QTEST_GUILESS_MAIN(TstPipeWire)
#include "tst_pipewire.moc"
