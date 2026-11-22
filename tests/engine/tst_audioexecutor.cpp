#include "engine/AudioExecutor.h"
#include "engine/CueEngine.h"
#include "model/BuiltinCueTypes.h"
#include "support/ManualClock.h"
#include "support/ModelHelpers.h"

#include <QtTest>

using namespace cueba;
using namespace cueba::test;
using namespace std::chrono_literals;

namespace {

// Moteur audio de test : enregistre les appels, état de lecture piloté par le test. N'existe
// que dans les tests, jamais dans l'application.
struct Played {
    AudioSourceSpec spec;
    PlaybackState state = PlaybackState::Unloaded;
    std::optional<Error> error;
    ClockTime startedAt{};
    int loads = 0, starts = 0, pauses = 0, resumes = 0;
    std::vector<std::pair<StopMode, Duration>> stops;
    bool destroyed = false;
};

class FakeInstance final : public IPlaybackInstance {
public:
    explicit FakeInstance(std::shared_ptr<Played> p) : m_p(std::move(p)) {}
    ~FakeInstance() override { m_p->destroyed = true; }
    InstanceId id() const override { return 1; }
    Result<void> load() override
    {
        ++m_p->loads;
        if (m_p->state == PlaybackState::Unloaded)
            m_p->state = PlaybackState::Ready;
        return {};
    }
    Result<void> start(ClockTime at) override
    {
        ++m_p->starts;
        m_p->startedAt = at;
        m_p->state = PlaybackState::Running;
        return {};
    }
    void pause() override { ++m_p->pauses; }
    void resume() override { ++m_p->resumes; }
    void stop(StopMode mode, Duration fade) override { m_p->stops.emplace_back(mode, fade); }
    Result<void> seek(MediaTime) override { return {}; }
    void setLevel(double, Duration) override {}
    void setLoop(PlaybackLoop) override {}
    PlaybackSnapshot snapshot() const override
    {
        PlaybackSnapshot s;
        s.state = m_p->state;
        s.error = m_p->error;
        return s;
    }

private:
    std::shared_ptr<Played> m_p;
};

class FakeAudio final : public IAudioEngine {
public:
    std::vector<std::shared_ptr<Played>> played;
    std::optional<Error> refuse;
    std::vector<Duration> panics;
    std::vector<AudioDeviceInfo> devices() const override { return {}; }
    Result<void> applyPatch(const AudioPatch&) override { return {}; }
    Result<std::unique_ptr<IPlaybackInstance>> createInstance(const AudioSourceSpec& spec) override
    {
        if (refuse)
            return *refuse;
        auto p = std::make_shared<Played>();
        p->spec = spec;
        played.push_back(p);
        return std::unique_ptr<IPlaybackInstance>(std::make_unique<FakeInstance>(p));
    }
    void setMasterLevel(double) override {}
    void panic(Duration fade) override { panics.push_back(fade); }
    AudioDiagnostics diagnostics() const override { return {}; }
};

struct Rig {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    std::shared_ptr<FakeAudio> audio = std::make_shared<FakeAudio>();
    ManualClock clock;
    std::unique_ptr<CueEngine> engine;
    std::vector<EngineEvent> events;
    CueListId list = CueListId::generate();
    ProjectBuilder builder{ProjectId::generate(), QStringLiteral("P"), types};

    explicit Rig(bool withAudio = true)
    {
        if (!builder.addCueList(list, QStringLiteral("L")).ok())
            qFatal("liste");
        engine = std::make_unique<CueEngine>(clock, createBuiltinExecutorRegistry(withAudio ? audio : nullptr));
        engine->setEventHandler([this](const EngineEvent& e) { events.push_back(e); });
    }
    CueId audioCue(const char* number, const std::function<void(Cue&)>& setup = {})
    {
        Cue c = makeCue(*types, cuetype::Audio, number);
        auto* p = c.paramsAs<AudioParams>();
        p->file = QStringLiteral("/media/ambiance.wav");
        p->levelDb = -3.0;
        p->fadeOut = Duration(1500000);
        p->fadeShape = AudioFadeShape::Linear;
        p->output = QStringLiteral("Retours");
        if (setup)
            setup(c);
        return addCue(builder, std::move(c), ContainerRef::list(list));
    }
    CueId memo(const char* number) { return addCue(builder, makeCue(*types, cuetype::Memo, number), ContainerRef::list(list)); }
    void build() { engine->setProject(std::make_shared<const Project>(builder.project())); }
    void advance(Duration d)
    {
        clock.advance(d);
        engine->tick();
    }
    int count(EngineEvent::Type t, CueId cue) const
    {
        return int(std::count_if(events.begin(), events.end(), [&](const EngineEvent& e) { return e.type == t && e.cue == cue; }));
    }
    QString message(EngineEvent::Type t, CueId cue) const
    {
        for (const auto& e : events)
            if (e.type == t && e.cue == cue)
                return e.message;
        return {};
    }
};

} // namespace

class TstAudioExecutor : public QObject {
    Q_OBJECT
private slots:
    void startsAtLogicalTimeAndFollows()
    {
        // N6 : la cue démarre à l'instant logique, avec ses paramètres ; la fin réelle de la
        // lecture la termine, et l'Auto-Follow lance la suivante.
        Rig r;
        const CueId a = r.audioCue("1", [](Cue& c) { c.continueMode = ContinueMode::AutoFollow; });
        const CueId next = r.memo("2");
        r.build();
        r.clock.advance(2s);
        r.engine->start(a);
        QCOMPARE(r.audio->played.size(), size_t(1));
        const auto& p = *r.audio->played[0];
        QCOMPARE(p.startedAt, r.clock.now());
        QCOMPARE(p.spec.media.absolutePath, QStringLiteral("/media/ambiance.wav"));
        QCOMPARE(p.spec.levelDb, -3.0);
        QCOMPARE(p.spec.output.value, QStringLiteral("Retours"));
        QCOMPARE(p.spec.fadeShape, FadeShape::Linear);
        QCOMPARE(p.spec.cue, a);
        QCOMPARE(r.engine->state(a), CueRunState::Running);
        r.advance(1s);
        QCOMPARE(r.engine->state(a), CueRunState::Running); // la lecture continue
        r.audio->played[0]->state = PlaybackState::Ended;
        r.advance(10ms);
        QCOMPARE(r.count(EngineEvent::Type::Finished, a), 1);
        QCOMPARE(r.count(EngineEvent::Type::Started, next), 1);
        QVERIFY(r.audio->played[0]->destroyed);
        QVERIFY(r.audio->played[0]->stops.empty()); // fin normale : aucun arrêt demandé
    }

    void stopFadesPanicCutsAndPauseIsForwarded()
    {
        Rig r;
        const CueId a = r.audioCue("1");
        r.build();
        r.engine->start(a);
        r.engine->stop(a);
        QCOMPARE(r.audio->played[0]->stops.size(), size_t(1));
        QCOMPARE(r.audio->played[0]->stops[0].first, StopMode::Fade); // fondu de sortie de la cue
        QCOMPARE(r.count(EngineEvent::Type::Stopped, a), 1);

        // Pause : transmise ; la fin de lecture n'est pas relevée pendant la pause.
        r.engine->start(a);
        auto& p = *r.audio->played[1];
        r.engine->pause(a);
        QCOMPARE(p.pauses, 1);
        p.state = PlaybackState::Ended;
        r.advance(1s);
        QCOMPARE(r.engine->state(a), CueRunState::Paused);
        r.engine->resume(a);
        QCOMPARE(p.resumes, 1);
        r.advance(10ms);
        QCOMPARE(r.engine->state(a), CueRunState::Idle);

        // PANIC : moteur audio coupé sans fondu, avant l'arrêt des cues.
        r.engine->start(a);
        r.engine->panic();
        QCOMPARE(r.audio->panics, std::vector<Duration>{Duration(0)});
        QCOMPARE(r.engine->activeCount(), size_t(0));

        // Arrêt venu du moteur audio lui-même : la cue s'arrête aussi.
        r.engine->start(a);
        r.audio->played.back()->state = PlaybackState::Stopped;
        r.advance(10ms);
        QCOMPARE(r.engine->state(a), CueRunState::Idle);
    }

    void errorsCarryTheirMessage()
    {
        Rig r;
        const CueId a = r.audioCue("1");
        r.build();
        r.audio->refuse = Error{ErrorCode::NotFound, QStringLiteral("Sortie audio « Retours » non reliée à un périphérique.")};
        r.engine->start(a);
        QCOMPARE(r.message(EngineEvent::Type::Error, a), QStringLiteral("Sortie audio « Retours » non reliée à un périphérique."));
        r.audio->refuse.reset();
        r.events.clear();
        r.engine->start(a);
        r.audio->played[0]->state = PlaybackState::Error;
        r.audio->played[0]->error = Error{ErrorCode::IoError, QStringLiteral("Sortie « razer » perdue (débranchée ou retirée).")};
        r.advance(10ms);
        QCOMPARE(r.message(EngineEvent::Type::Error, a), QStringLiteral("Sortie « razer » perdue (débranchée ou retirée)."));

        // Sans moteur audio : message clair, rien ne plante.
        Rig none(false);
        const CueId b = none.audioCue("1");
        none.build();
        none.engine->start(b);
        QVERIFY(none.message(EngineEvent::Type::Error, b).startsWith(QStringLiteral("Moteur audio indisponible")));
        // Fichier vide : refusé par la validation, avant toute lecture.
        Rig v;
        const CueId c = v.audioCue("1", [](Cue& cue) { cue.paramsAs<AudioParams>()->file.clear(); });
        v.build();
        v.engine->start(c);
        QVERIFY(v.message(EngineEvent::Type::Error, c).contains(QStringLiteral("pas de fichier audio")));
        QVERIFY(v.audio->played.empty());
    }

    void playheadPreloadsAndGoReusesIt()
    {
        Rig r;
        const CueId a = r.audioCue("1");
        const CueId b = r.audioCue("2");
        r.build();
        r.engine->setPlayhead(a);
        QCOMPARE(r.audio->played.size(), size_t(1));
        QCOMPARE(r.audio->played[0]->loads, 1); // préchargée
        r.engine->setPlayhead(a);              // déjà prête : rien de plus
        QCOMPARE(r.audio->played.size(), size_t(1));
        QVERIFY(r.engine->go().ok()); // GO : l'instance préchargée part ; la suivante est préparée après
        QCOMPARE(r.audio->played[0]->starts, 1);
        QCOMPARE(r.engine->playhead(), b);
        QCOMPARE(r.audio->played.size(), size_t(2));
        QCOMPARE(r.audio->played[1]->spec.cue, b);
        QCOMPARE(r.audio->played[1]->loads, 1);
        QCOMPARE(r.audio->played[1]->starts, 0);
        r.engine->setPlayhead(b); // déjà prête
        QCOMPARE(r.audio->played.size(), size_t(2));

        // Paramètres changés après la préparation : l'instance périmée est abandonnée.
        Rig s;
        const CueId x = s.audioCue("1");
        s.build();
        s.engine->setPlayhead(x);
        Cue changed = *s.builder.project().findCue(x);
        changed.paramsAs<AudioParams>()->levelDb = -20.0;
        ProjectBuilder b2(ProjectId::generate(), QStringLiteral("P2"), s.types);
        const CueListId l2 = CueListId::generate();
        QVERIFY(b2.addCueList(l2, QStringLiteral("L")).ok());
        addCue(b2, std::move(changed), ContainerRef::list(l2));
        s.engine->setProject(std::make_shared<const Project>(b2.project()));
        s.engine->start(x);
        QCOMPARE(s.audio->played.size(), size_t(2));
        QVERIFY(s.audio->played[0]->destroyed);
        QCOMPARE(s.audio->played[1]->spec.levelDb, -20.0);
    }
};

QTEST_GUILESS_MAIN(TstAudioExecutor)
#include "tst_audioexecutor.moc"
