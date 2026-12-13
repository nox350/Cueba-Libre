#include "engine/EngineHost.h"
#include "support/FakeAudioEngine.h"
#include "support/ModelHelpers.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include "platform/TimerResolution.h"

#include <QtTest>

using namespace cueba;
using namespace cueba::test;
using namespace std::chrono_literals;

namespace {

// Horloge réelle qu'un test peut faire sauter en avant (depuis son thread) : simule un réveil
// en retard du minuteur sans dépendre de la charge de la machine.
class ShiftableClock final : public IClock {
public:
    ClockTime now() const override { return m_base.now() + Duration(m_shiftUs.load()); }
    void jump(Duration d) { m_shiftUs.fetch_add(d.count()); }

private:
    SteadyClock m_base;
    std::atomic<Duration::rep> m_shiftUs{0};
};

struct HostBench {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    ProjectBuilder builder{ProjectId::generate(), QStringLiteral("Hôte"), types};
    CueListId list = CueListId::generate();
    std::shared_ptr<ShiftableClock> clock = std::make_shared<ShiftableClock>();
    EngineHost host{createBuiltinExecutorRegistry(), clock};
    std::vector<EngineEvent> events;
    QObject guard;

    HostBench()
    {
        if (!builder.addCueList(list, QStringLiteral("L")).ok())
            qFatal("liste");
        QObject::connect(&host, &EngineHost::eventOccurred, &guard, [this](const EngineEvent& e) { events.push_back(e); });
    }
    CueId wait(const QString& number, Duration d, const ContainerRef& parent)
    {
        Cue c = makeCue(*types, cuetype::Wait, number);
        c.paramsAs<WaitParams>()->duration = d;
        return addCue(builder, std::move(c), parent);
    }
    void publish() { host.setProject(std::make_shared<const Project>(builder.project())); }
    int count(EngineEvent::Type t, CueId cue) const
    {
        return static_cast<int>(std::count_if(events.begin(), events.end(),
                                              [&](const EngineEvent& e) { return e.type == t && e.cue == cue; }));
    }
};

} // namespace

class TstEngineHost : public QObject {
    Q_OBJECT
private slots:
    void goRunsInEngineThreadAndAdvances()
    {
        HostBench b;
        const CueId w1 = b.wait("1", 60ms, ContainerRef::list(b.list));
        const CueId w2 = b.wait("2", 10ms, ContainerRef::list(b.list));
        b.publish();
        b.host.setPlayhead(w1);
        QElapsedTimer timer;
        qint64 elapsed = -1; // mesuré à la réception du signal, pas au sondage de QTRY
        const TimerResolution timers; // comme l'application (K36 : minuteurs de Windows à 1 ms)
        QObject::connect(&b.host, &EngineHost::eventOccurred, &b.guard, [&](const EngineEvent& e) {
            if (e.type == EngineEvent::Type::Finished && e.cue == w1)
                elapsed = timer.nsecsElapsed() / 1000;
        });
        timer.start();
        b.host.go();
        b.host.sync();
        QCOMPARE(b.host.state(w1), CueRunState::Running);
        QCOMPARE(b.host.status().playhead, w2);
        QVERIFY(b.host.hasActiveCues());
        QTRY_COMPARE_WITH_TIMEOUT(b.count(EngineEvent::Type::Finished, w1), 1, 2000);
        qInfo("Attente de 60 ms terminée et reçue par le thread de l'interface après %lld µs",
              static_cast<long long>(elapsed));
        QVERIFY(elapsed >= 60000);
        // Machines virtuelles partagées de GitHub Actions : mesure non probante, signalée (K35).
        if (elapsed >= 60000 + 20000 && qEnvironmentVariable("GITHUB_ACTIONS") == QLatin1String("true"))
            QSKIP(qPrintable(QStringLiteral("Délai non vérifiable sur GitHub Actions : %1 µs pour une attente de 60 ms, "
                                            "sur machine virtuelle partagée ; à mesurer sur une vraie machine.")
                                 .arg(elapsed)));
        QVERIFY2(elapsed < 60000 + 20000, "réveil du moteur ou livraison beaucoup trop tardifs");
        QTRY_VERIFY(!b.host.hasActiveCues());
    }

    void goWithoutPlayheadReportsFailure()
    {
        HostBench b;
        b.publish();
        QSignalSpy failed(&b.host, &EngineHost::operationFailed);
        b.host.go();
        b.host.sync();
        QCOMPARE(failed.count(), 1);
        QVERIFY(failed.at(0).at(0).toString().contains(QStringLiteral("tête de lecture")));
    }

    void stopAndStopAll()
    {
        HostBench b;
        const CueId w1 = b.wait("1", 10s, ContainerRef::list(b.list));
        const CueId w2 = b.wait("2", 10s, ContainerRef::list(b.list));
        b.publish();
        b.host.start(w1);
        b.host.start(w2);
        b.host.sync();
        QCOMPARE(b.host.status().active.size(), size_t(2));
        b.host.stop(w1);
        b.host.sync();
        QCOMPARE(b.host.state(w1), CueRunState::Idle);
        QCOMPARE(b.host.state(w2), CueRunState::Running);
        b.host.stopAll();
        b.host.sync();
        QVERIFY(!b.host.hasActiveCues());
        QCOMPARE(b.count(EngineEvent::Type::Stopped, w2), 1);
    }

    void transportCommandsOfStep6bGoThroughTheHost()
    {
        // Étape 6b : déplacement, « Lancer à… » et relance après un échec passent par l'hôte ; un
        // refus arrive par operationFailed ; les positions d'échec sont publiées dans l'état.
        auto types = createBuiltinCueTypeRegistry();
        auto audio = std::make_shared<FakeAudio>();
        EngineHost host{createBuiltinExecutorRegistry(audio)};
        ProjectBuilder builder{ProjectId::generate(), QStringLiteral("P"), types};
        const CueListId list = CueListId::generate();
        const AudioOutputDefId out = AudioOutputDefId::generate();
        QVERIFY(builder.addCueList(list, QStringLiteral("L")).ok());
        QVERIFY(builder.addAudioOutput({out, QStringLiteral("Principale"), 2}).ok());
        Cue c = makeCue(*types, cuetype::Audio, QStringLiteral("1"));
        c.media = MediaRef{QStringLiteral("/media/son.wav"), std::nullopt, std::nullopt};
        c.paramsAs<AudioParams>()->output = out;
        const CueId a = addCue(builder, std::move(c), ContainerRef::list(list));
        host.setProject(std::make_shared<const Project>(builder.project()));
        QSignalSpy failed(&host, &EngineHost::operationFailed);
        host.seek(a, 1s);
        host.sync();
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("La cue « 1 » ne joue pas : pas de déplacement."));
        host.startAt(a, {Duration(20s), 0});
        host.sync();
        QTRY_COMPARE(host.state(a), CueRunState::Running);
        std::shared_ptr<Played> played;
        {
            std::lock_guard lock(audio->mutex);
            played = audio->played.back();
        }
        QCOMPARE(played->spec.startAt, std::optional<MediaTime>(MediaTime(20'000'000)));
        host.seek(a, 40s);
        host.sync();
        QCOMPARE(played->seeks, std::vector<MediaTime>{MediaTime(40'000'000)});
        host.restartAtFailure(a, 0s); // aucune position d'échec : refus
        host.sync();
        QTRY_COMPARE(failed.size(), 2);
        QCOMPARE(failed.at(1).at(0).toString(), QStringLiteral("Aucune position d'échec connue pour « 1 »."));
        QVERIFY(host.status().failures.empty());
    }

    void destructionWithRunningCuesIsClean()
    {
        auto b = std::make_unique<HostBench>();
        const CueId w = b->wait("1", 10s, ContainerRef::list(b->list));
        b->publish();
        b->host.start(w);
        b->host.sync();
        QCOMPARE(b->host.state(w), CueRunState::Running);
        b.reset(); // arrête les cues et le thread, sans attente de 10 s ni accès invalide
    }

    void wakeupsAreMeasuredAndLogged()
    {
        // K35, K36 : la ponctualité des réveils est mesurée dans l'application même et son bilan
        // écrit dans le journal à la fermeture (essais sur vraies machines, point 6).
        auto b = std::make_unique<HostBench>();
        QCOMPARE(b->host.wakeupStats().count, 0);
        const CueId w1 = b->wait("1", 30ms, ContainerRef::list(b->list));
        const CueId w2 = b->wait("2", 30ms, ContainerRef::list(b->list));
        b->publish();
        b->host.start(w1);
        b->host.start(w2);
        QTRY_COMPARE_WITH_TIMEOUT(b->count(EngineEvent::Type::Finished, w2), 1, 2000);
        const EngineWakeupStats stats = b->host.wakeupStats();
        QVERIFY(stats.count >= 1);
        QVERIFY(stats.worst >= Duration(0) && stats.total >= stats.worst);
        QVERIFY(stats.late <= stats.count);
        qInfo("Réveils : %d, retard maximal %lld µs", stats.count, static_cast<long long>(stats.worst.count()));
        QTest::ignoreMessage(stats.late > 0 ? QtWarningMsg : QtInfoMsg,
                             QRegularExpression(QStringLiteral("^Réveils du moteur de cues : %1, retard moyen .* ms, "
                                                               "maximal .* ms, %2 de 5 ms ou plus")
                                                    .arg(stats.count)
                                                    .arg(stats.late)));
        b.reset();
    }

    void lateWakeupIsLoggedWithItsTime()
    {
        // K36 : un réveil en retard est écrit au journal dès qu'il se produit (l'heure de la
        // ligne permet de le rapprocher de ce que faisait l'opérateur).
        auto b = std::make_unique<HostBench>();
        const CueId w = b->wait("1", 30ms, ContainerRef::list(b->list));
        b->publish();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(
                                               "^Réveil du moteur de cues en retard de \\d+\\.\\d\\d ms \\(critère D5 : moins de 5 ms\\)$")));
        b->host.start(w);
        b->host.sync();        // départ traité, minuteur armé sur l'échéance de 30 ms
        b->clock->jump(200ms); // le minuteur se réveillera 200 ms « après » l'échéance
        QTRY_COMPARE_WITH_TIMEOUT(b->count(EngineEvent::Type::Finished, w), 1, 2000);
        QVERIFY(b->host.wakeupStats().late >= 1);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("^Réveils du moteur de cues : ")));
        b.reset();
    }

    void manyWakeupsStayPunctualWhileOperationsArrive()
    {
        // K36 : 200 échéances réelles (toutes les 5 ms pendant 1 s) pendant que l'interface dépose
        // une opération toutes les millisecondes. Chaque dépôt réveille le thread moteur, qui doit
        // retrouver son échéance sans retard (critère D5 : aucun réveil de 5 ms ou plus).
        auto b = std::make_unique<HostBench>();
        const TimerResolution timers; // comme l'application
        std::vector<CueId> cues;
        for (int i = 1; i <= 200; ++i)
            cues.push_back(b->wait(QString::number(i), std::chrono::milliseconds(5 * i), ContainerRef::list(b->list)));
        b->publish();
        for (const CueId& c : cues)
            b->host.start(c);
        QTimer chatter;
        chatter.setTimerType(Qt::PreciseTimer);
        QObject::connect(&chatter, &QTimer::timeout, &b->guard, [&] { b->host.setPlayhead(cues.front()); });
        chatter.start(1);
        QTRY_COMPARE_WITH_TIMEOUT(b->count(EngineEvent::Type::Finished, cues.back()), 1, 5000);
        chatter.stop();
        const EngineWakeupStats stats = b->host.wakeupStats();
        qInfo("Réveils : %d, retard moyen %lld µs, maximal %lld µs, %d de 5 ms ou plus", stats.count,
              static_cast<long long>(stats.total.count() / std::max(stats.count, 1)),
              static_cast<long long>(stats.worst.count()), stats.late);
        for (const CueId& c : cues)
            QCOMPARE(b->count(EngineEvent::Type::Finished, c), 1);
        if (stats.late > 0 && qEnvironmentVariable("GITHUB_ACTIONS") == QLatin1String("true"))
            QSKIP(qPrintable(QStringLiteral("Critère D5 non vérifiable sur GitHub Actions : %1 réveil(s) de 5 ms ou plus, "
                                            "maximum %2 µs, sur machine virtuelle partagée ; à mesurer sur une vraie machine.")
                                 .arg(stats.late)
                                 .arg(stats.worst.count())));
        QCOMPARE(stats.late, 0);
        QVERIFY(stats.count >= 100); // réveils ponctuels : les échéances ne se regroupent pas
    }

    void wakeupStatsCountsLateWakeups()
    {
        EngineWakeupStats s;
        s.add(Duration(-200)); // minuteur un peu en avance : compté comme ponctuel
        s.add(std::chrono::milliseconds(1));
        s.add(std::chrono::milliseconds(5));
        s.add(std::chrono::milliseconds(12));
        QCOMPARE(s.count, 4);
        QCOMPARE(s.late, 2);
        QCOMPARE(s.worst, Duration(12000));
        QCOMPARE(s.total, Duration(18000));
    }

    void lateWakeupsAreDetailedAtMostOncePerSecond()
    {
        // K36 : chaque retard est écrit au journal avec son heure, mais au plus une ligne par
        // seconde ; la ligne suivante dit combien de retards ont été tus entre-temps.
        EngineWakeupStats s;
        const ClockTime t0{std::chrono::seconds(100)};
        int undetailed = -1;
        QVERIFY(s.shouldDetail(t0, undetailed));
        QCOMPARE(undetailed, 0);
        QVERIFY(!s.shouldDetail(t0 + std::chrono::milliseconds(10), undetailed));
        QVERIFY(!s.shouldDetail(t0 + std::chrono::milliseconds(999), undetailed));
        QVERIFY(s.shouldDetail(t0 + std::chrono::milliseconds(1000), undetailed));
        QCOMPARE(undetailed, 2);
        QVERIFY(s.shouldDetail(t0 + std::chrono::seconds(5), undetailed));
        QCOMPARE(undetailed, 0);
    }
};

QTEST_GUILESS_MAIN(TstEngineHost)
#include "tst_enginehost.moc"
