#include "engine/CueEngine.h"
#include "support/ManualClock.h"
#include "support/ModelHelpers.h"
#include "model/Validation.h"

#include "platform/TimerResolution.h"

#include <QtTest>

#include <thread>

using namespace cueba;
using namespace cueba::test;
using namespace std::chrono_literals;

namespace {

QString typeName(EngineEvent::Type t)
{
    switch (t) {
    case EngineEvent::Type::PreWaitStarted: return QStringLiteral("PreWait");
    case EngineEvent::Type::Started: return QStringLiteral("Start");
    case EngineEvent::Type::Finished: return QStringLiteral("End");
    case EngineEvent::Type::PostWaitStarted: return QStringLiteral("PostWait");
    case EngineEvent::Type::Stopped: return QStringLiteral("Stop");
    case EngineEvent::Type::Skipped: return QStringLiteral("Skip");
    case EngineEvent::Type::Ignored: return QStringLiteral("Ignore");
    case EngineEvent::Type::Warning: return QStringLiteral("Warn");
    case EngineEvent::Type::Error: return QStringLiteral("Error");
    case EngineEvent::Type::Panic: return QStringLiteral("Panic");
    case EngineEvent::Type::Paused: return QStringLiteral("Pause");
    case EngineEvent::Type::Resumed: return QStringLiteral("Resume");
    }
    return {};
}

// Banc d'essai : projet construit au fil de l'eau, horloge manuelle, trace des événements.
struct Bench {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    std::shared_ptr<ExecutorRegistry> executors = createBuiltinExecutorRegistry();
    ProjectBuilder builder{ProjectId::generate(), QStringLiteral("Banc"), types};
    CueListId list = CueListId::generate();
    ManualClock clock;
    std::unique_ptr<CueEngine> engine;
    std::vector<EngineEvent> events;

    Bench()
    {
        if (!builder.addCueList(list, QStringLiteral("L")).ok())
            qFatal("liste");
    }
    ContainerRef root() const { return ContainerRef::list(list); }

    CueId add(const CueTypeId& type, const QString& number, const ContainerRef& parent,
              const std::function<void(Cue&)>& setup = {})
    {
        Cue cue = makeCue(*types, type, number);
        if (setup)
            setup(cue);
        return addCue(builder, std::move(cue), parent);
    }
    CueId wait(const QString& number, Duration d, const ContainerRef& parent, Duration post = Duration(0))
    {
        return add(cuetype::Wait, number, parent, [&](Cue& c) {
            c.paramsAs<WaitParams>()->duration = d;
            c.postWait = post;
        });
    }
    // Cue Attente (ou Mémo si d == 0) avec continuation.
    CueId chained(const QString& number, Duration d, ContinueMode mode, Duration post, const ContainerRef& parent,
                  Duration pre = Duration(0))
    {
        return add(d > Duration(0) ? cuetype::Wait : cuetype::Memo, number, parent, [&](Cue& c) {
            if (auto* w = c.paramsAs<WaitParams>())
                w->duration = d;
            c.continueMode = mode;
            c.postWait = post;
            c.preWait = pre;
        });
    }
    CueId group(const QString& number, GroupMode mode, const ContainerRef& parent, int loops = 1)
    {
        return add(cuetype::Group, number, parent, [&](Cue& c) {
            c.paramsAs<GroupParams>()->mode = mode;
            c.paramsAs<GroupParams>()->loop.count = loops;
        });
    }

    std::shared_ptr<const Project> project;
    void startEngine()
    {
        project = std::make_shared<const Project>(builder.project());
        engine = std::make_unique<CueEngine>(clock, executors);
        engine->setProject(project);
        engine->setEventHandler([this](const EngineEvent& e) { events.push_back(e); });
    }
    void advance(Duration d)
    {
        clock.advance(d);
        engine->tick();
    }
    QString label(CueId id) const
    {
        const Cue* c = project->findCue(id);
        return c ? c->number.text() : QStringLiteral("?");
    }
    // Trace « Type:numéro@ms » des événements des types donnés.
    QStringList trace(std::initializer_list<EngineEvent::Type> keep = {EngineEvent::Type::Started,
                                                                       EngineEvent::Type::Finished}) const
    {
        QStringList out;
        for (const auto& e : events)
            if (std::find(keep.begin(), keep.end(), e.type) != keep.end())
                out << QStringLiteral("%1:%2@%3")
                           .arg(typeName(e.type), label(e.cue))
                           .arg(std::chrono::duration_cast<std::chrono::milliseconds>(e.at.time_since_epoch()).count());
        return out;
    }
    int count(EngineEvent::Type t, CueId cue) const
    {
        return static_cast<int>(std::count_if(events.begin(), events.end(),
                                              [&](const EngineEvent& e) { return e.type == t && e.cue == cue; }));
    }
};

// Type et exécuteur définis uniquement ici (A9) : le moteur n'est pas modifié pour les accueillir.
struct CounterParams final : CueParamsBase<CounterParams> {
    friend bool operator==(const CounterParams&, const CounterParams&) = default;
};
class CounterType final : public ICueType {
public:
    CueTypeId id() const override { return QStringLiteral("test.counter"); }
    CueCategory category() const override { return CueCategory::Control; }
    QString displayName() const override { return QStringLiteral("Compteur"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<CounterParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject&) const override
    {
        return std::unique_ptr<CueParams>(std::make_unique<CounterParams>());
    }
    QJsonObject writeParams(const CueParams&) const override { return {}; }
};
int g_counter = 0;
class CounterRun final : public ICueRun {
public:
    explicit CounterRun(RunContext& c) : m_c(c) {}
    void start() override
    {
        ++g_counter;
        m_c.finish();
    }

private:
    RunContext& m_c;
};
class CounterExecutor final : public ICueExecutor {
public:
    std::unique_ptr<ICueRun> createRun(RunContext& c) const override { return std::make_unique<CounterRun>(c); }
};

// Type « sonde », défini uniquement ici (phase 3, étape 5) : compte les préparations, les PANIC,
// les pauses et les reprises transmises à l'exécution ; échoue au démarrage si la cue s'appelle
// « échec » ; sinon reste en cours jusqu'à son arrêt.
struct ProbeParams final : CueParamsBase<ProbeParams> {
    friend bool operator==(const ProbeParams&, const ProbeParams&) = default;
};
class ProbeType final : public ICueType {
public:
    CueTypeId id() const override { return QStringLiteral("test.probe"); }
    CueCategory category() const override { return CueCategory::Control; }
    QString displayName() const override { return QStringLiteral("Sonde"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<ProbeParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject&) const override
    {
        return std::unique_ptr<CueParams>(std::make_unique<ProbeParams>());
    }
    QJsonObject writeParams(const CueParams&) const override { return {}; }
};
struct ProbeCounts {
    std::vector<CueId> prepared;
    int panics = 0, pauses = 0, resumes = 0;
    std::vector<Duration> panicFades;
};
ProbeCounts g_probe;
class ProbeRun final : public ICueRun {
public:
    explicit ProbeRun(RunContext& c) : m_c(c) {}
    void start() override
    {
        if (m_c.cue().name == QStringLiteral("échec"))
            m_c.fail(QStringLiteral("fichier illisible"));
    }
    void pause() override { ++g_probe.pauses; }
    void resume() override { ++g_probe.resumes; }

private:
    RunContext& m_c;
};
class ProbeExecutor final : public ICueExecutor {
public:
    std::unique_ptr<ICueRun> createRun(RunContext& c) const override { return std::make_unique<ProbeRun>(c); }
    void prepare(const Cue& cue, const Project&) const override { g_probe.prepared.push_back(cue.id()); }
    void panic(Duration fade) const override
    {
        ++g_probe.panics;
        g_probe.panicFades.push_back(fade);
    }
};

} // namespace

class TstEngine : public QObject {
    Q_OBJECT
private slots:
    void goRunsPlayheadAndAdvances()
    {
        Bench b;
        const CueId a = b.add(cuetype::Memo, "1", b.root());
        const CueId w = b.wait("2", 1s, b.root());
        const CueId c = b.add(cuetype::Memo, "3", b.root());
        b.startEngine();
        QCOMPARE(b.engine->go().error().code, ErrorCode::InvalidState); // pas de tête de lecture

        b.engine->setPlayhead(a);
        QVERIFY(b.engine->go().ok());
        QCOMPARE(b.engine->playhead(), w);
        QVERIFY(b.engine->go().ok());
        QCOMPARE(b.engine->playhead(), c);
        QCOMPARE(b.engine->state(w), CueRunState::Running);
        QVERIFY(b.engine->go().ok());
        QVERIFY(b.engine->playhead().isNull());
        b.advance(1s);
        QCOMPARE(b.trace(), (QStringList{"Start:1@0", "End:1@0", "Start:2@0", "Start:3@0", "End:3@0", "End:2@1000"}));
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void playheadInsideGroupAdvancesAmongSiblings()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        const CueId x = b.add(cuetype::Memo, "1.1", ContainerRef::group(g));
        const CueId y = b.add(cuetype::Memo, "1.2", ContainerRef::group(g));
        b.startEngine();
        b.engine->setPlayhead(x);
        QVERIFY(b.engine->go().ok());
        QCOMPARE(b.engine->playhead(), y);
    }

    void sequentialGroupTiming()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        b.wait("1.1", 1s, ContainerRef::group(g), 500ms); // post-attente 0,5 s avant le suivant
        b.wait("1.2", 2s, ContainerRef::group(g));
        b.add(cuetype::Memo, "1.3", ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        for (int i = 0; i < 50; ++i)
            b.advance(100ms);
        QCOMPARE(b.trace(), (QStringList{"Start:1@0", "Start:1.1@0", "End:1.1@1000", "Start:1.2@1500",
                                         "End:1.2@3500", "Start:1.3@3500", "End:1.3@3500", "End:1@3500"}));
    }

    void timingIndependentOfTickGranularity()
    {
        // Les instants logiques ne dépendent pas de la fréquence des réveils : pas de dérive.
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        for (int i = 1; i <= 20; ++i)
            b.wait(QStringLiteral("1.%1").arg(i), 333ms, ContainerRef::group(g), 1ms);
        b.startEngine();
        b.engine->start(g);
        b.advance(7s); // un seul réveil tardif
        const QStringList fine = b.trace();
        Bench c;
        const CueId g2 = c.group("1", GroupMode::Sequential, c.root());
        for (int i = 1; i <= 20; ++i)
            c.wait(QStringLiteral("1.%1").arg(i), 333ms, ContainerRef::group(g2), 1ms);
        c.startEngine();
        c.engine->start(g2);
        for (int i = 0; i < 7000; ++i)
            c.advance(1ms);
        QCOMPARE(c.trace(), fine);
        // 20 × 333 + 20 × 1 : la post-attente du dernier enfant fait partie de la séquence du groupe.
        QCOMPARE(fine.last(), QStringLiteral("End:1@6680"));
    }

    void parallelGroupStartsTogether()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Parallel, b.root());
        b.wait("1.1", 1s, ContainerRef::group(g));
        b.wait("1.2", 2s, ContainerRef::group(g));
        b.add(cuetype::Memo, "1.3", ContainerRef::group(g));
        b.startEngine();
        b.clock.advance(250ms);
        b.engine->start(g);
        b.advance(3s);
        QCOMPARE(b.trace(), (QStringList{"Start:1@250", "Start:1.1@250", "Start:1.2@250", "Start:1.3@250",
                                         "End:1.3@250", "End:1.1@1250", "End:1.2@2250", "End:1@2250"}));
    }

    void nestedGroups()
    {
        // 1 séquentiel [ 1.1 parallèle [ 1.1.1 séquentiel [W 1 s, W 1 s], W 1,5 s ], Mémo ]
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        const CueId p = b.group("1.1", GroupMode::Parallel, ContainerRef::group(g));
        const CueId s = b.group("1.1.1", GroupMode::Sequential, ContainerRef::group(p));
        b.wait("1.1.1.1", 1s, ContainerRef::group(s));
        b.wait("1.1.1.2", 1s, ContainerRef::group(s));
        b.wait("1.1.2", 1500ms, ContainerRef::group(p));
        b.add(cuetype::Memo, "1.2", ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(5s);
        QCOMPARE(b.trace(), (QStringList{
            "Start:1@0", "Start:1.1@0", "Start:1.1.1@0", "Start:1.1.1.1@0", "Start:1.1.2@0",
            "End:1.1.1.1@1000", "Start:1.1.1.2@1000", "End:1.1.2@1500", "End:1.1.1.2@2000",
            "End:1.1.1@2000", "End:1.1@2000", "Start:1.2@2000", "End:1.2@2000", "End:1@2000"}));
    }

    void preWaitAndPostWait()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        b.add(cuetype::Memo, "1.1", ContainerRef::group(g), [](Cue& c) {
            c.preWait = 300ms;
            c.postWait = 200ms;
        });
        b.add(cuetype::Memo, "1.2", ContainerRef::group(g), [](Cue& c) { c.preWait = 100ms; });
        b.startEngine();
        b.engine->start(g);
        b.advance(150ms);
        QCOMPARE(b.engine->state(b.project->cueLists().front().children.front()), CueRunState::Running);
        b.advance(1s);
        QCOMPARE(b.trace({EngineEvent::Type::PreWaitStarted, EngineEvent::Type::Started}),
                 (QStringList{"Start:1@0", "PreWait:1.1@0", "Start:1.1@300", "PreWait:1.2@500", "Start:1.2@600"}));
    }

    void preWaitOnRealClock()
    {
        // Critère D5 : sur l'horloge réelle, écart < 5 ms sur 100 essais.
        const TimerResolution timers; // comme l'application (K36 : minuteurs de Windows à 1 ms)
        auto types = createBuiltinCueTypeRegistry();
        ProjectBuilder builder(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(builder.addCueList(list, QStringLiteral("L")).ok());
        Cue memo = makeCue(*types, cuetype::Memo, "1");
        memo.preWait = 20ms;
        const CueId id = addCue(builder, std::move(memo), ContainerRef::list(list));
        auto project = std::make_shared<const Project>(std::move(builder).build());

        SteadyClock clock;
        CueEngine engine(clock, createBuiltinExecutorRegistry());
        engine.setProject(project);
        Duration worst{0};
        ClockTime actual{};
        engine.setEventHandler([&](const EngineEvent& e) {
            if (e.type == EngineEvent::Type::Started)
                actual = clock.now();
        });
        for (int trial = 0; trial < 100; ++trial) {
            const ClockTime requested = clock.now();
            engine.start(id);
            while (engine.activeCount() > 0) {
                if (auto next = engine.nextWakeup()) {
                    const auto wait = *next - clock.now();
                    if (wait > Duration(0))
                        std::this_thread::sleep_for(wait);
                }
                engine.tick();
            }
            worst = std::max(worst, std::chrono::abs((actual - requested) - Duration(20ms)));
        }
        qInfo("Écart maximal mesuré sur 100 pré-attentes de 20 ms : %lld µs", static_cast<long long>(worst.count()));
        // Sur les machines virtuelles partagées de GitHub Actions, un fil peut être suspendu bien
        // plus de 5 ms : la mesure n'y prouve rien dans un sens ni dans l'autre. Elle est alors
        // signalée (test « sauté », valeur affichée), jamais comptée comme réussie (K35).
        if (worst >= 5ms && qEnvironmentVariable("GITHUB_ACTIONS") == QLatin1String("true"))
            QSKIP(qPrintable(QStringLiteral("Critère D5 non vérifiable sur GitHub Actions : écart de %1 µs mesuré "
                                            "sur machine virtuelle partagée ; à mesurer sur une vraie machine.")
                                 .arg(worst.count())));
        QVERIFY2(worst < 5ms, qPrintable(QString::number(worst.count())));
    }

    void stopAllAndStopSubtree()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Parallel, b.root());
        const CueId w11 = b.wait("1.1", 10s, ContainerRef::group(g));
        const CueId w12 = b.wait("1.2", 10s, ContainerRef::group(g));
        const CueId other = b.wait("2", 10s, b.root());
        b.startEngine();
        b.engine->start(g);
        b.engine->start(other);
        QCOMPARE(b.engine->activeCount(), size_t(4));

        b.advance(1s);
        b.engine->stop(g); // la cue et ses descendants seulement
        QCOMPARE(b.engine->state(g), CueRunState::Idle);
        QCOMPARE(b.engine->state(w11), CueRunState::Idle);
        QCOMPARE(b.engine->state(w12), CueRunState::Idle);
        QCOMPARE(b.engine->state(other), CueRunState::Running);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, w11), 1);
        QCOMPARE(b.count(EngineEvent::Type::Finished, g), 0);

        b.engine->start(g);
        b.engine->stopAll();
        QCOMPARE(b.engine->activeCount(), size_t(0));
        b.advance(20s);
        QCOMPARE(b.count(EngineEvent::Type::Finished, w11), 0); // aucune tâche fantôme
        QVERIFY(!b.engine->nextWakeup());
    }

    void stopCueStopsTargets()
    {
        Bench b;
        const CueId w = b.wait("1", 10s, b.root());
        const CueId s = b.add(cuetype::Stop, "2", b.root(), [&](Cue& c) { c.targets = {w}; });
        b.startEngine();
        b.engine->setPlayhead(w);
        QVERIFY(b.engine->go().ok());
        b.advance(1s);
        QVERIFY(b.engine->go().ok());
        QCOMPARE(b.engine->state(w), CueRunState::Idle);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, w), 1);
        QCOMPARE(b.count(EngineEvent::Type::Finished, s), 1);
    }

    void stopCueInsideOwnGroup()
    {
        // Une cue Arrêter qui arrête son propre groupe : aucun accès invalide, tout s'arrête.
        Bench b;
        const CueId g = b.group("1", GroupMode::Parallel, b.root());
        b.wait("1.1", 10s, ContainerRef::group(g));
        b.add(cuetype::Stop, "1.2", ContainerRef::group(g), [&](Cue& c) { c.targets = {g}; });
        b.startEngine();
        b.engine->start(g);
        QCOMPARE(b.engine->activeCount(), size_t(0));
        QCOMPARE(b.count(EngineEvent::Type::Stopped, g), 1);
    }

    void externalStopInterruptsSequence()
    {
        // Enfant d'un groupe séquentiel arrêté de l'extérieur : la séquence ne continue pas,
        // le groupe passe à l'état arrêté.
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        const CueId w11 = b.wait("1.1", 10s, ContainerRef::group(g), 2s);
        const CueId w12 = b.wait("1.2", 1s, ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(1s);
        b.engine->stop(w11);
        QCOMPARE(b.engine->state(g), CueRunState::Idle);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, w11), 1);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, g), 1);
        QCOMPARE(b.count(EngineEvent::Type::Finished, g), 0);
        b.advance(30s);
        QCOMPARE(b.count(EngineEvent::Type::Started, w12), 0);
        QVERIFY(!b.engine->nextWakeup());
    }

    void externalStopByStopCuePropagatesToOuterSequence()
    {
        // Arrêt par une cue Arrêter d'un enfant imbriqué : le groupe interne puis le groupe
        // externe (séquentiels) s'arrêtent ; la suite de la séquence externe ne démarre pas.
        Bench b;
        const CueId outer = b.group("1", GroupMode::Sequential, b.root());
        const CueId inner = b.group("1.1", GroupMode::Sequential, ContainerRef::group(outer));
        const CueId w = b.wait("1.1.1", 10s, ContainerRef::group(inner));
        const CueId after = b.wait("1.2", 1s, ContainerRef::group(outer));
        const CueId stopCue = b.add(cuetype::Stop, "2", b.root(), [&](Cue& c) { c.targets = {w}; });
        b.startEngine();
        b.engine->start(outer);
        b.advance(1s);
        b.engine->start(stopCue);
        QCOMPARE(b.engine->activeCount(), size_t(0));
        QCOMPARE(b.count(EngineEvent::Type::Stopped, inner), 1);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, outer), 1);
        b.advance(30s);
        QCOMPARE(b.count(EngineEvent::Type::Started, after), 0);
    }

    void externalStopInParallelGroup()
    {
        // En parallèle, les autres enfants continuent ; le groupe se termine ensuite à l'état
        // arrêté, sans passage de boucle suivant.
        Bench b;
        const CueId g = b.group("1", GroupMode::Parallel, b.root(), 3);
        const CueId w11 = b.wait("1.1", 10s, ContainerRef::group(g));
        const CueId w12 = b.wait("1.2", 5s, ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(1s);
        b.engine->stop(w11);
        QCOMPARE(b.engine->state(w12), CueRunState::Running);
        QCOMPARE(b.engine->state(g), CueRunState::Running);
        b.advance(4s);
        QCOMPARE(b.count(EngineEvent::Type::Finished, w12), 1);
        QCOMPARE(b.engine->state(g), CueRunState::Idle);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, g), 1);
        QCOMPARE(b.count(EngineEvent::Type::Finished, g), 0);
        QCOMPARE(b.count(EngineEvent::Type::Started, w12), 1); // pas de 2e passage
    }

    void stopDuringPostWaitStopsGroup()
    {
        // STOP sur le groupe pendant la post-attente d'un enfant : aucune reprise ultérieure.
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        b.wait("1.1", 1s, ContainerRef::group(g), 5s);
        const CueId w12 = b.wait("1.2", 1s, ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(2s);
        b.engine->stop(g);
        b.advance(10s);
        QCOMPARE(b.count(EngineEvent::Type::Started, w12), 0);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, g), 1);
    }

    void retriggerIsIgnored()
    {
        Bench b;
        const CueId w = b.wait("1", 2s, b.root());
        b.startEngine();
        b.engine->start(w);
        b.advance(500ms);
        b.engine->start(w);
        b.engine->start(w);
        b.advance(2s);
        QCOMPARE(b.count(EngineEvent::Type::Started, w), 1);
        QCOMPARE(b.count(EngineEvent::Type::Ignored, w), 2);
        QCOMPARE(b.count(EngineEvent::Type::Finished, w), 1);
        b.engine->start(w); // terminée : peut être relancée
        QCOMPARE(b.count(EngineEvent::Type::Started, w), 2);
    }

    void disabledCueSkipped()
    {
        // Dans un groupe : la cue désactivée n'est pas exécutée et la séquence continue.
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        b.add(cuetype::Memo, "1.1", ContainerRef::group(g));
        const CueId skipped = b.add(cuetype::Wait, "1.2", ContainerRef::group(g), [](Cue& x) {
            x.enabled = false;
            x.paramsAs<WaitParams>()->duration = 1s;
        });
        b.add(cuetype::Memo, "1.3", ContainerRef::group(g));
        const CueId offRoot = b.add(cuetype::Memo, "2", b.root(), [](Cue& c) { c.enabled = false; });
        const CueId last = b.add(cuetype::Memo, "3", b.root());
        b.startEngine();
        b.engine->start(g);
        QCOMPARE(b.trace(), (QStringList{"Start:1@0", "Start:1.1@0", "End:1.1@0", "Start:1.3@0", "End:1.3@0", "End:1@0"}));
        QCOMPARE(b.count(EngineEvent::Type::Skipped, skipped), 1);

        // GO sur une cue désactivée : non exécutée, la tête de lecture avance.
        b.engine->setPlayhead(offRoot);
        QVERIFY(b.engine->go().ok());
        QCOMPARE(b.count(EngineEvent::Type::Skipped, offRoot), 1);
        QCOMPARE(b.count(EngineEvent::Type::Started, offRoot), 0);
        QCOMPARE(b.engine->playhead(), last);
    }

    void groupLoops()
    {
        Bench b;
        const CueId seq = b.group("1", GroupMode::Sequential, b.root(), 3);
        const CueId w = b.wait("1.1", 1s, ContainerRef::group(seq));
        const CueId par = b.group("2", GroupMode::Parallel, b.root(), 2);
        const CueId pw = b.wait("2.1", 500ms, ContainerRef::group(par));
        b.wait("2.2", 1s, ContainerRef::group(par));
        b.startEngine();
        b.engine->start(seq);
        b.engine->start(par);
        b.advance(10s);
        QCOMPARE(b.count(EngineEvent::Type::Started, w), 3);
        QCOMPARE(b.count(EngineEvent::Type::Started, pw), 2);
        QStringList ends = b.trace({EngineEvent::Type::Finished});
        QVERIFY(ends.contains(QStringLiteral("End:1@3000")));
        QVERIFY(ends.contains(QStringLiteral("End:2@2000")));
    }

    void infiniteLoopRunsUntilStopped()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root(), 0);
        const CueId w = b.wait("1.1", 100ms, ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(1050ms);
        QCOMPARE(b.count(EngineEvent::Type::Started, w), 11);
        b.engine->stop(g);
        b.advance(1s);
        QCOMPARE(b.count(EngineEvent::Type::Started, w), 11);
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void zeroDurationLoopIsInterrupted()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root(), 0);
        b.add(cuetype::Memo, "1.1", ContainerRef::group(g));
        const CueId empty = b.group("2", GroupMode::Parallel, b.root(), 5);
        b.startEngine();
        b.engine->start(g);
        b.engine->start(empty);
        QCOMPARE(b.engine->activeCount(), size_t(0));
        QCOMPARE(b.count(EngineEvent::Type::Warning, g), 1);
        QCOMPARE(b.count(EngineEvent::Type::Finished, g), 1);
        QCOMPARE(b.count(EngineEvent::Type::Warning, empty), 1);
    }

    void invalidTargetNotExecuted()
    {
        Bench b;
        const CueId s = b.add(cuetype::Stop, "1", b.root(), [](Cue& c) { c.targets = {CueId::generate()}; });
        b.startEngine();
        b.engine->start(s);
        QCOMPARE(b.count(EngineEvent::Type::Error, s), 1);
        QCOMPARE(b.count(EngineEvent::Type::Started, s), 0);
    }

    void unknownTypeNotExecuted()
    {
        Bench b;
        Cue alien(CueId::generate(), QStringLiteral("future.laser"), std::make_unique<UnknownParams>());
        const CueId id = addCue(b.builder, std::move(alien), b.root());
        b.startEngine();
        b.engine->start(id);
        QCOMPARE(b.count(EngineEvent::Type::Error, id), 1);
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void startCycleTerminates()
    {
        Bench b;
        Cue a = makeCue(*b.types, cuetype::Start, "1");
        Cue c = makeCue(*b.types, cuetype::Start, "2");
        a.targets = {c.id()};
        c.targets = {a.id()};
        const CueId aId = addCue(b.builder, std::move(a), b.root());
        const CueId cId = addCue(b.builder, std::move(c), b.root());
        b.startEngine();
        b.engine->start(aId);
        b.advance(1s);
        QCOMPARE(b.count(EngineEvent::Type::Started, aId), 1);
        QCOMPARE(b.count(EngineEvent::Type::Started, cId), 1);
        QCOMPARE(b.count(EngineEvent::Type::Ignored, aId), 1);
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void longTriggerChainIsBounded()
    {
        Bench b;
        std::vector<Cue> chain;
        for (int i = 0; i < 100; ++i)
            chain.push_back(makeCue(*b.types, cuetype::Start, QString::number(i + 1)));
        for (int i = 0; i + 1 < 100; ++i)
            chain[size_t(i)].targets = {chain[size_t(i + 1)].id()};
        chain.back().targets = {};
        const CueId first = chain.front().id();
        for (Cue& c : chain)
            addCue(b.builder, std::move(c), b.root());
        b.startEngine();
        b.engine->start(first);
        QCOMPARE(static_cast<int>(std::count_if(b.events.begin(), b.events.end(),
                                                [](const EngineEvent& e) { return e.type == EngineEvent::Type::Started; })),
                 CueEngine::kMaxTriggerDepth);
        QVERIFY(std::any_of(b.events.begin(), b.events.end(),
                            [](const EngineEvent& e) { return e.type == EngineEvent::Type::Error; }));
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void startCueTriggersTargetIndependently()
    {
        Bench b;
        const CueId w = b.wait("1", 2s, b.root());
        const CueId s = b.add(cuetype::Start, "2", b.root(), [&](Cue& c) { c.targets = {w}; });
        b.startEngine();
        b.engine->start(s);
        QCOMPARE(b.engine->state(s), CueRunState::Idle);
        QCOMPARE(b.engine->state(w), CueRunState::Running);
        b.advance(2s);
        QCOMPARE(b.count(EngineEvent::Type::Finished, w), 1);
    }

    void runningCuesKeepTheirSnapshot()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        b.wait("1.1", 1s, ContainerRef::group(g));
        b.add(cuetype::Memo, "1.2", ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        // Nouveau projet vide pendant l'exécution : le groupe en cours termine son déroulement.
        b.engine->setProject(std::make_shared<const Project>(ProjectBuilder::createEmpty("Vide", b.types)));
        b.advance(2s);
        QVERIFY(b.trace().contains(QStringLiteral("Start:1.2@1000")));
        QVERIFY(b.trace().contains(QStringLiteral("End:1@1000")));
    }

    // ---- Phase 2 : Auto-Continue et Auto-Follow (règles R1 à R9, ARCHITECTURE §4.5) ----

    void autoContinueStartsNextFromActionStart()
    {
        // R2 : début de l'action (après la pré-attente) + post-attente ; post-attente nulle = ensemble.
        Bench b;
        const CueId one = b.chained("1", 2s, ContinueMode::AutoContinue, 1s, b.root(), 500ms);
        b.add(cuetype::Memo, "2", b.root());
        b.chained("3", 1s, ContinueMode::AutoContinue, Duration(0), b.root());
        b.add(cuetype::Memo, "4", b.root());
        b.startEngine();
        b.engine->start(one);
        b.advance(3s);
        QCOMPARE(b.trace({EngineEvent::Type::PreWaitStarted, EngineEvent::Type::Started, EngineEvent::Type::Finished}),
                 (QStringList{"PreWait:1@0", "Start:1@500", "Start:2@1500", "End:2@1500", "End:1@2500"}));
        b.events.clear();
        b.engine->start(b.project->cueLists().front().children[2]);
        QCOMPARE(b.trace(), (QStringList{"Start:3@3000", "Start:4@3000", "End:4@3000"}));
    }

    void autoFollowStartsNextAfterEndPlusPostWait()
    {
        // R3 et R5 : fin de l'action + post-attente ; la cue reste active en post-attente.
        Bench b;
        const CueId one = b.chained("1", 1s, ContinueMode::AutoFollow, 500ms, b.root());
        const CueId two = b.add(cuetype::Memo, "2", b.root());
        b.startEngine();
        b.engine->start(one);
        b.advance(1200ms);
        QCOMPARE(b.engine->state(one), CueRunState::PostWait);
        QCOMPARE(b.engine->state(two), CueRunState::Idle);
        b.advance(1s);
        QCOMPARE(b.trace({EngineEvent::Type::Started, EngineEvent::Type::Finished, EngineEvent::Type::PostWaitStarted}),
                 (QStringList{"Start:1@0", "End:1@1000", "PostWait:1@1000", "Start:2@1500", "End:2@1500"}));
        QCOMPARE(b.count(EngineEvent::Type::Finished, one), 1);
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void mixedChainExactTimes()
    {
        // F1 : AC (post 200 ms) → AF (post 300 ms) → aucune ; la 4e cue ne part pas.
        Bench b;
        const CueId one = b.chained("1", 1s, ContinueMode::AutoContinue, 200ms, b.root());
        b.chained("2", 1s, ContinueMode::AutoFollow, 300ms, b.root());
        b.chained("3", 500ms, ContinueMode::DoNotContinue, 5s, b.root());
        const CueId four = b.add(cuetype::Memo, "4", b.root());
        b.startEngine();
        b.engine->start(one);
        for (int i = 0; i < 100; ++i)
            b.advance(70ms); // réveils irréguliers par rapport aux échéances
        QCOMPARE(b.trace(), (QStringList{"Start:1@0", "Start:2@200", "End:1@1000", "End:2@1200", "Start:3@1500",
                                         "End:3@2000"}));
        QCOMPARE(b.count(EngineEvent::Type::Started, four), 0);
        QCOMPARE(b.engine->activeCount(), size_t(0)); // la post-attente de 3 (sans continuation) n'attend rien
    }

    void autoContinuePostWaitLongerThanAction()
    {
        Bench b;
        const CueId one = b.chained("1", Duration(0), ContinueMode::AutoContinue, 1s, b.root());
        const CueId two = b.add(cuetype::Memo, "2", b.root());
        b.startEngine();
        b.engine->start(one);
        QCOMPARE(b.engine->state(one), CueRunState::PostWait);
        b.advance(500ms);
        QCOMPARE(b.engine->state(two), CueRunState::Idle);
        b.advance(500ms);
        QCOMPARE(b.trace({EngineEvent::Type::Started, EngineEvent::Type::Finished, EngineEvent::Type::PostWaitStarted}),
                 (QStringList{"Start:1@0", "End:1@0", "PostWait:1@0", "Start:2@1000", "End:2@1000"}));
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void stopCancelsContinuation()
    {
        // R4, R5 (F3) : STOP pendant l'action ou la post-attente annule la continuation.
        Bench b;
        const CueId af = b.chained("1", 1s, ContinueMode::AutoFollow, 2s, b.root());
        const CueId afNext = b.add(cuetype::Memo, "2", b.root());
        const CueId ac = b.chained("3", 5s, ContinueMode::AutoContinue, 1s, b.root());
        const CueId acNext = b.add(cuetype::Memo, "4", b.root());
        const CueId af2 = b.chained("5", 1s, ContinueMode::AutoFollow, Duration(0), b.root());
        const CueId af2Next = b.add(cuetype::Memo, "6", b.root());
        b.startEngine();
        b.engine->start(af);
        b.engine->start(ac);
        b.engine->start(af2);
        b.advance(500ms);
        b.engine->stop(ac);  // avant l'échéance Auto-Continue
        b.engine->stop(af2); // pendant l'action
        b.advance(1s);
        QCOMPARE(b.engine->state(af), CueRunState::PostWait);
        b.engine->stop(af); // pendant la post-attente
        QCOMPARE(b.count(EngineEvent::Type::Stopped, af), 1);
        b.advance(10s);
        QCOMPARE(b.count(EngineEvent::Type::Started, afNext), 0);
        QCOMPARE(b.count(EngineEvent::Type::Started, acNext), 0);
        QCOMPARE(b.count(EngineEvent::Type::Started, af2Next), 0);
        QVERIFY(!b.engine->nextWakeup());
    }

    void chainSkipsDisabledCue()
    {
        Bench b;
        const CueId one = b.chained("1", Duration(0), ContinueMode::AutoFollow, Duration(0), b.root());
        const CueId off = b.add(cuetype::Memo, "2", b.root(), [](Cue& c) { c.enabled = false; });
        const CueId three = b.add(cuetype::Memo, "3", b.root());
        b.startEngine();
        b.engine->start(one);
        QCOMPARE(b.count(EngineEvent::Type::Skipped, off), 1);
        QCOMPARE(b.count(EngineEvent::Type::Started, three), 1);
    }

    void failedCueDoesNotContinue()
    {
        // R4 (cas de l'erreur) : une cue en erreur ne déclenche pas sa continuation, en
        // Auto-Continue comme en Auto-Follow. À distinguer de R1 : quand c'est la sœur SUIVANTE
        // qui est invalide, la chaîne de la cue précédente la saute et continue.
        for (ContinueMode mode : {ContinueMode::AutoContinue, ContinueMode::AutoFollow}) {
            Bench b;
            const CueId broken = b.add(cuetype::Stop, "1", b.root(), [&](Cue& c) {
                c.targets = {CueId::generate()}; // cible absente du projet
                c.continueMode = mode;
            });
            const CueId after = b.add(cuetype::Memo, "2", b.root());
            b.startEngine();
            b.engine->start(broken);
            b.advance(std::chrono::milliseconds(100));
            QCOMPARE(b.count(EngineEvent::Type::Error, broken), 1);
            QCOMPARE(b.count(EngineEvent::Type::Started, after), 0);
            QCOMPARE(b.engine->activeCount(), size_t(0));
        }
        // R1 : sœur suivante invalide sautée, la chaîne continue.
        Bench b;
        const CueId one = b.chained("1", Duration(0), ContinueMode::AutoFollow, Duration(0), b.root());
        const CueId broken = b.add(cuetype::Stop, "2", b.root(), [](Cue& c) { c.targets = {CueId::generate()}; });
        const CueId three = b.add(cuetype::Memo, "3", b.root());
        b.startEngine();
        b.engine->start(one);
        QCOMPARE(b.count(EngineEvent::Type::Error, broken), 1);
        QCOMPARE(b.count(EngineEvent::Type::Started, three), 1);
    }

    void goSkipsTheChain()
    {
        // R8 : la tête de lecture passe après les cues que la chaîne va déclencher.
        Bench b;
        const CueId one = b.chained("1", Duration(0), ContinueMode::AutoFollow, Duration(0), b.root());
        b.add(cuetype::Memo, "2", b.root(), [](Cue& c) { c.enabled = false; });
        b.chained("3", Duration(0), ContinueMode::AutoContinue, Duration(0), b.root());
        const CueId four = b.add(cuetype::Memo, "4", b.root());
        const CueId five = b.add(cuetype::Memo, "5", b.root());
        const CueId six = b.chained("6", Duration(0), ContinueMode::AutoFollow, Duration(0), b.root());
        b.add(cuetype::Memo, "7", b.root());
        b.startEngine();
        b.engine->setPlayhead(one);
        QVERIFY(b.engine->go().ok());
        QCOMPARE(b.engine->playhead(), five);
        QCOMPARE(b.count(EngineEvent::Type::Started, four), 1);
        b.engine->setPlayhead(six);
        QVERIFY(b.engine->go().ok());
        QVERIFY(b.engine->playhead().isNull()); // chaîne jusqu'à la fin de la liste
    }

    void startCueTriggerFollowsContinuation()
    {
        // R9 : la continuation vaut pour une cue lancée par une cue Démarrer.
        Bench b;
        const CueId target = b.chained("1", Duration(0), ContinueMode::AutoFollow, Duration(0), b.root());
        const CueId next = b.add(cuetype::Memo, "2", b.root());
        const CueId start = b.add(cuetype::Start, "3", b.root(), [&](Cue& c) { c.targets = {target}; });
        b.startEngine();
        b.engine->start(start);
        QCOMPARE(b.count(EngineEvent::Type::Started, next), 1);
    }

    void continuationCyclesAreBounded()
    {
        // Cycle sans délai (1 → 2 → Démarrer 1) : 1 est encore active, le déclenchement est ignoré.
        Bench b;
        const CueId one = b.chained("1", Duration(0), ContinueMode::AutoFollow, Duration(0), b.root());
        b.add(cuetype::Start, "2", b.root(), [&](Cue& c) { c.targets = {one}; });
        // Cycle avec délai (3 → 4 qui relance 3 après 10 ms) : au 2e tour, 4 est encore en cours
        // quand 3 la relance ; le déclenchement est ignoré et le cycle s'éteint (politique Ignore).
        const CueId three = b.chained("3", Duration(0), ContinueMode::AutoFollow, Duration(0), b.root());
        const CueId four = b.add(cuetype::Start, "4", b.root(), [&](Cue& c) {
            c.targets = {three};
            c.preWait = 10ms;
        });
        b.startEngine();
        b.engine->start(one);
        QCOMPARE(b.engine->activeCount(), size_t(0));
        QCOMPARE(b.count(EngineEvent::Type::Ignored, one), 1);
        QVERIFY(!findTriggerCycles(*b.project).empty()); // signalé statiquement

        b.engine->start(three);
        b.advance(1s);
        QCOMPARE(b.count(EngineEvent::Type::Started, three), 2);
        QCOMPARE(b.count(EngineEvent::Type::Ignored, four), 1);
        QCOMPARE(b.engine->activeCount(), size_t(0));
        QVERIFY(!b.engine->nextWakeup());
    }

    void sequentialGroupWithAutoContinueChild()
    {
        // R6 : un enfant en Auto-Continue chevauche la suite ; le groupe attend tous ses enfants.
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        b.chained("1.1", 1s, ContinueMode::AutoContinue, Duration(0), ContainerRef::group(g));
        b.wait("1.2", 2s, ContainerRef::group(g));
        b.chained("1.3", 500ms, ContinueMode::AutoContinue, 2s, ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(10s);
        QCOMPARE(b.trace(), (QStringList{"Start:1@0", "Start:1.1@0", "Start:1.2@0", "End:1.1@1000", "End:1.2@2000",
                                         "Start:1.3@2000", "End:1.3@2500", "End:1@4000"}));
    }

    void externalStopDuringChildPostWaitInterruptsGroup()
    {
        Bench b;
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        const CueId w = b.wait("1.1", 1s, ContainerRef::group(g), 3s);
        const CueId after = b.add(cuetype::Memo, "1.2", ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(2s);
        QCOMPARE(b.engine->state(w), CueRunState::PostWait);
        b.engine->stop(w);
        QCOMPARE(b.engine->state(g), CueRunState::Idle);
        QCOMPARE(b.count(EngineEvent::Type::Stopped, g), 1);
        b.advance(5s);
        QCOMPARE(b.count(EngineEvent::Type::Started, after), 0);
    }

    void parallelGroupIgnoresChildContinuation()
    {
        // R7 : jamais de double exécution ; avertissement de validation.
        Bench b;
        const CueId g = b.group("1", GroupMode::Parallel, b.root());
        const CueId first = b.chained("1.1", Duration(0), ContinueMode::AutoFollow, Duration(0), ContainerRef::group(g));
        const CueId second = b.wait("1.2", 1s, ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(2s);
        QCOMPARE(b.count(EngineEvent::Type::Started, second), 1);
        QCOMPARE(b.count(EngineEvent::Type::Ignored, second), 0);
        QCOMPARE(b.count(EngineEvent::Type::Finished, g), 1);
        const auto issues = validateProject(*b.project);
        QVERIFY(std::any_of(issues.begin(), issues.end(), [&](const ValidationIssue& i) {
            return i.cue == first && i.kind == IssueKind::IgnoredContinuation && i.severity == IssueSeverity::Warning;
        }));
    }

    void panicStopsEverythingAndClearsSchedule()
    {
        // F4 : pré-attente, post-attente, groupes imbriqués, arrêt différé en attente : plus rien après.
        Bench b;
        const CueId pre = b.add(cuetype::Memo, "1", b.root(), [](Cue& c) { c.preWait = 5s; });
        const CueId post = b.chained("2", 1s, ContinueMode::AutoFollow, 10s, b.root());
        const CueId afterPost = b.add(cuetype::Memo, "3", b.root());
        const CueId outer = b.group("4", GroupMode::Sequential, b.root(), 0);
        const CueId inner = b.group("4.1", GroupMode::Parallel, ContainerRef::group(outer));
        b.wait("4.1.1", 2s, ContainerRef::group(inner));
        b.startEngine();
        b.engine->start(pre);
        b.engine->start(post);
        b.engine->start(outer);
        b.advance(1500ms);
        QCOMPARE(b.engine->state(post), CueRunState::PostWait);
        QCOMPARE(b.engine->activeCount(), size_t(5));
        b.engine->panic();
        QCOMPARE(b.engine->activeCount(), size_t(0));
        QVERIFY(!b.engine->nextWakeup());
        QCOMPARE(std::count_if(b.events.begin(), b.events.end(),
                               [](const EngineEvent& e) { return e.type == EngineEvent::Type::Panic; }),
                 1);
        b.advance(30s);
        QCOMPARE(b.count(EngineEvent::Type::Started, pre), 0);
        QCOMPARE(b.count(EngineEvent::Type::Started, afterPost), 0);
    }

    void panicWithFadeThenSecondPanicCuts()
    {
        // 0.3.1 : PANIC en fondu ; un second PANIC pendant le fondu coupe ; après le fondu, un
        // PANIC est de nouveau un premier appui.
        Bench b;
        b.executors->add(QStringLiteral("test.probe"), std::make_unique<ProbeExecutor>());
        QVERIFY(b.types->add(std::make_unique<ProbeType>()).ok());
        const CueId w = b.wait("1", 10s, b.root());
        b.startEngine();
        g_probe = {};
        b.engine->start(w);
        b.engine->panic(1s);
        QCOMPARE(b.engine->activeCount(), size_t(0)); // les cues s'arrêtent tout de suite
        b.advance(500ms);
        b.engine->panic(1s); // pendant le fondu
        b.advance(2s);
        b.engine->panic(1s); // fondu fini : premier appui
        QCOMPARE(g_probe.panicFades, (std::vector<Duration>{1s, Duration(0), 1s}));
        QStringList messages;
        for (const EngineEvent& e : b.events)
            if (e.type == EngineEvent::Type::Panic)
                messages << e.message;
        QCOMPARE(messages.size(), 3);
        QVERIFY(messages[0].contains(QStringLiteral("baisse en 1.0 s")));
        QVERIFY(messages[1].contains(QStringLiteral("second appui")));
    }

    // ---- Phase 3, étape 5 : pause, reprise, redémarrage, échec, PANIC, préparation ----

    void pauseSuspendsRemainingTime()
    {
        // Attente de 1 s : pause à 300 ms pendant 5 s ; elle finit 700 ms après la reprise (6,0 s).
        Bench b;
        const CueId w = b.wait("1", 1s, b.root());
        b.startEngine();
        b.engine->start(w);
        b.advance(300ms);
        b.engine->pause(w);
        QCOMPARE(b.engine->state(w), CueRunState::Paused);
        b.advance(5s);
        QCOMPARE(b.engine->state(w), CueRunState::Paused);
        b.engine->pause(w); // déjà en pause : sans effet
        b.engine->resume(w);
        QCOMPARE(b.engine->state(w), CueRunState::Running);
        b.advance(699ms);
        QCOMPARE(b.engine->state(w), CueRunState::Running);
        b.advance(1ms);
        QCOMPARE(b.engine->state(w), CueRunState::Idle);
        QCOMPARE(b.trace({EngineEvent::Type::Started, EngineEvent::Type::Paused, EngineEvent::Type::Resumed,
                          EngineEvent::Type::Finished}),
                 (QStringList{"Start:1@0", "Pause:1@300", "Resume:1@5300", "End:1@6000"}));
    }

    void pauseDuringPreWaitAndPostWait()
    {
        // Pré-attente de 500 ms (pause à 200 ms, 1 s) ; Auto-Follow avec post-attente de 400 ms
        // (pause à 100 ms dans la post-attente, 2 s) : la suivante part après les temps restants.
        Bench b;
        const CueId a = b.chained("1", 0ms, ContinueMode::AutoFollow, 400ms, b.root(), 500ms);
        const CueId next = b.add(cuetype::Memo, "2", b.root());
        b.startEngine();
        b.engine->start(a);
        b.advance(200ms);
        b.engine->pause(a);
        b.advance(1s);
        b.engine->resume(a); // à 1 200 ms, il reste 300 ms de pré-attente
        b.advance(300ms);    // action (Mémo) à 1 500 ms, puis post-attente
        QCOMPARE(b.engine->state(a), CueRunState::PostWait);
        b.advance(100ms);
        b.engine->pause(a);
        b.advance(2s);
        QCOMPARE(b.count(EngineEvent::Type::Started, next), 0);
        b.engine->resume(a); // à 3 600 ms, il reste 300 ms de post-attente
        b.advance(299ms);
        QCOMPARE(b.count(EngineEvent::Type::Started, next), 0);
        b.advance(1ms);
        QCOMPARE(b.trace({EngineEvent::Type::Started}), (QStringList{"Start:1@1500", "Start:2@3900"}));
    }

    void groupPauseAndPauseAll()
    {
        // Un groupe en pause met ses enfants en pause ; Tout mettre en pause / Tout reprendre.
        Bench b;
        b.executors->add(QStringLiteral("test.probe"), std::make_unique<ProbeExecutor>());
        QVERIFY(b.types->add(std::make_unique<ProbeType>()).ok());
        const CueId g = b.group("1", GroupMode::Parallel, b.root());
        const CueId w = b.wait("1.1", 1s, ContainerRef::group(g));
        const CueId probe = b.add(QStringLiteral("test.probe"), "1.2", ContainerRef::group(g));
        const CueId other = b.wait("2", 1s, b.root());
        b.startEngine();
        g_probe = {};
        b.engine->start(g);
        b.engine->start(other);
        b.advance(500ms);
        b.engine->pause(g);
        QCOMPARE(b.engine->state(w), CueRunState::Paused);
        QCOMPARE(b.engine->state(probe), CueRunState::Paused);
        QCOMPARE(b.engine->state(other), CueRunState::Running);
        QCOMPARE(g_probe.pauses, 1);
        b.engine->pauseAll();
        QCOMPARE(b.engine->state(other), CueRunState::Paused);
        b.advance(10s);
        b.engine->resumeAll();
        QCOMPARE(g_probe.resumes, 1);
        b.advance(500ms);
        QCOMPARE(b.engine->state(w), CueRunState::Idle);
        QCOMPARE(b.engine->state(other), CueRunState::Idle);
        QCOMPARE(b.engine->state(probe), CueRunState::Running); // la sonde attend son arrêt
        // Une cue arrêtée pendant sa pause s'arrête normalement.
        b.engine->pause(g);
        b.engine->stop(g);
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void restartFromTheBeginning()
    {
        Bench b;
        const CueId w = b.wait("1", 1s, b.root());
        b.startEngine();
        b.engine->start(w);
        b.advance(600ms);
        b.engine->restart(w);
        QCOMPARE(b.engine->state(w), CueRunState::Running);
        b.advance(999ms);
        QCOMPARE(b.engine->state(w), CueRunState::Running);
        b.advance(1ms);
        QCOMPARE(b.trace({EngineEvent::Type::Started, EngineEvent::Type::Stopped, EngineEvent::Type::Finished}),
                 (QStringList{"Start:1@0", "Stop:1@600", "Start:1@600", "End:1@1600"}));
        b.engine->restart(w); // cue inactive : simple démarrage
        QCOMPARE(b.engine->state(w), CueRunState::Running);
    }

    void failEndsInErrorWithMessage()
    {
        // RunContext::fail : événement Error avec le message ; le groupe séquentiel parent s'arrête.
        Bench b;
        b.executors->add(QStringLiteral("test.probe"), std::make_unique<ProbeExecutor>());
        QVERIFY(b.types->add(std::make_unique<ProbeType>()).ok());
        const CueId g = b.group("1", GroupMode::Sequential, b.root());
        const CueId bad = b.add(QStringLiteral("test.probe"), "1.1", ContainerRef::group(g),
                                [](Cue& c) { c.name = QStringLiteral("échec"); });
        b.wait("1.2", 1s, ContainerRef::group(g));
        b.startEngine();
        b.engine->start(g);
        b.advance(1ms);
        QCOMPARE(b.engine->activeCount(), size_t(0));
        const auto it = std::find_if(b.events.begin(), b.events.end(), [&](const EngineEvent& e) {
            return e.type == EngineEvent::Type::Error && e.cue == bad;
        });
        QVERIFY(it != b.events.end());
        QCOMPARE(it->message, QStringLiteral("fichier illisible"));
        QCOMPARE(b.count(EngineEvent::Type::Stopped, g), 1);
    }

    void panicReachesExecutorsAndPlayheadPrepares()
    {
        Bench b;
        b.executors->add(QStringLiteral("test.probe"), std::make_unique<ProbeExecutor>());
        QVERIFY(b.types->add(std::make_unique<ProbeType>()).ok());
        const CueId p1 = b.add(QStringLiteral("test.probe"), "1", b.root());
        const CueId memo = b.add(cuetype::Memo, "2", b.root());
        b.startEngine();
        g_probe = {};
        b.engine->setPlayhead(p1); // préparation de la cue qui partira au GO
        b.engine->setPlayhead(memo); // le Mémo n'a rien à préparer
        QCOMPARE(g_probe.prepared, std::vector<CueId>{p1});
        b.engine->start(p1);
        b.engine->panic();
        QCOMPARE(g_probe.panics, 1);
        QCOMPARE(b.engine->activeCount(), size_t(0));
    }

    void playheadPreparesEverythingTheGoWillStart()
    {
        // K47 (essai Mac, piste de l'auteur) : tout ce qu'un GO lancera est préchargé d'avance,
        // pour que les cues qui partent ensemble ne chargent rien au moment du GO.
        Bench b;
        b.executors->add(QStringLiteral("test.probe"), std::make_unique<ProbeExecutor>());
        QVERIFY(b.types->add(std::make_unique<ProbeType>()).ok());
        const CueId par = b.add(cuetype::Group, "1", b.root(), [](Cue& c) {
            c.paramsAs<GroupParams>()->mode = GroupMode::Parallel;
            c.continueMode = ContinueMode::AutoContinue;
        });
        const CueId p11 = b.add(QStringLiteral("test.probe"), "1.1", ContainerRef::group(par));
        const CueId p12 = b.add(QStringLiteral("test.probe"), "1.2", ContainerRef::group(par));
        b.add(QStringLiteral("test.probe"), "1.3", ContainerRef::group(par), [](Cue& c) { c.enabled = false; });
        const CueId seq = b.group("1.4", GroupMode::Sequential, ContainerRef::group(par));
        const CueId s1 = b.add(QStringLiteral("test.probe"), "1.4.1", ContainerRef::group(seq));
        b.add(QStringLiteral("test.probe"), "1.4.2", ContainerRef::group(seq)); // plus tard : pas maintenant
        // Le groupe 1 enchaîne sur la 2 (pendant), qui enchaîne sur la 3 (à sa fin) ; la 4 attend un GO.
        const CueId p2 = b.add(QStringLiteral("test.probe"), "2", b.root(), [](Cue& c) { c.continueMode = ContinueMode::AutoFollow; });
        const CueId p3 = b.add(QStringLiteral("test.probe"), "3", b.root());
        b.add(QStringLiteral("test.probe"), "4", b.root());
        b.startEngine();
        g_probe = {};
        b.engine->setPlayhead(par);
        QCOMPARE(g_probe.prepared, (std::vector<CueId>{p11, p12, s1, p2, p3}));
    }

    void customTypeRunsWithoutEngineChanges()
    {
        auto types = createBuiltinCueTypeRegistry();
        QVERIFY(types->add(std::make_unique<CounterType>()).ok());
        auto executors = createBuiltinExecutorRegistry();
        QVERIFY(executors->add(QStringLiteral("test.counter"), std::make_unique<CounterExecutor>()));
        ProjectBuilder builder(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(builder.addCueList(list, QStringLiteral("L")).ok());
        const CueId g = addCue(builder, makeCue(*types, cuetype::Group, "1"), ContainerRef::list(list));
        for (int i = 0; i < 3; ++i)
            addCue(builder, makeCue(*types, QStringLiteral("test.counter")), ContainerRef::group(g));
        ManualClock clock;
        CueEngine engine(clock, executors);
        engine.setProject(std::make_shared<const Project>(std::move(builder).build()));
        g_counter = 0;
        engine.start(g);
        QCOMPARE(g_counter, 3);
        QCOMPARE(engine.activeCount(), size_t(0));
    }
};

QTEST_GUILESS_MAIN(TstEngine)
#include "tst_engine.moc"
