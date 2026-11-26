#include "engine/AudioExecutor.h"
#include "engine/CueEngine.h"
#include "model/BuiltinCueTypes.h"
#include "support/FakeAudioEngine.h"
#include "support/LogCapture.h"
#include "support/ManualClock.h"
#include "support/ModelHelpers.h"

#include <QtTest>

using namespace cueba;
using namespace cueba::test;
using namespace std::chrono_literals;

namespace {

struct Rig {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    std::shared_ptr<FakeAudio> audio = std::make_shared<FakeAudio>();
    ManualClock clock;
    std::unique_ptr<CueEngine> engine;
    std::vector<EngineEvent> events;
    CueListId list = CueListId::generate();
    ProjectBuilder builder{ProjectId::generate(), QStringLiteral("P"), types};
    AudioOutputDefId retours = AudioOutputDefId::generate();

    explicit Rig(bool withAudio = true)
    {
        if (!builder.addCueList(list, QStringLiteral("L")).ok() || !builder.addAudioOutput({retours, QStringLiteral("Retours"), 2}).ok())
            qFatal("liste");
        engine = std::make_unique<CueEngine>(clock, createBuiltinExecutorRegistry(withAudio ? audio : nullptr));
        engine->setEventHandler([this](const EngineEvent& e) { events.push_back(e); });
    }
    CueId audioCue(const char* number, const std::function<void(Cue&)>& setup = {})
    {
        Cue c = makeCue(*types, cuetype::Audio, number);
        auto* p = c.paramsAs<AudioParams>();
        c.media = MediaRef{QStringLiteral("/media/ambiance.wav"), std::nullopt, std::nullopt};
        p->levelDb = -3.0;
        p->fadeOut = Duration(1500000);
        p->fadeShape = AudioFadeShape::Linear;
        p->output = retours;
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
    void routingIsSentToTheEngineByOutputId()
    {
        // 6c : la matrice du modèle (canaux numérotés à partir de 1) arrive au moteur audio en
        // indices à partir de 0, sur la sortie logique de la cue, désignée par son identifiant.
        Rig r;
        const CueId a = r.audioCue("1", [](Cue& c) { c.paramsAs<AudioParams>()->routing = {{1, 2, -6.0}, {2, 1, 3.0}}; });
        r.build();
        r.engine->start(a);
        QCOMPARE(r.audio->played.size(), size_t(1));
        const auto& routing = r.audio->played[0]->spec.routing;
        QCOMPARE(routing.size(), size_t(2));
        QCOMPARE(routing[0].sourceChannel, 0);
        QCOMPARE(routing[0].outputChannel, 1);
        QCOMPARE(routing[0].gainDb, -6.0);
        QCOMPARE(routing[0].output.value, r.retours.toString());
        QCOMPARE(routing[1].sourceChannel, 1);
        QCOMPARE(routing[1].outputChannel, 0);
        QCOMPARE(routing[1].gainDb, 3.0);
    }

    void startsAtLogicalTimeAndFollows()
    {
        // N6 : la cue démarre à l'instant logique, avec ses paramètres ; la fin réelle de la
        // lecture la termine, et l'Auto-Follow lance la suivante.
        Rig r;
        const CueId a = r.audioCue("1", [](Cue& c) {
            c.continueMode = ContinueMode::AutoFollow;
            c.name = QStringLiteral("Ambiance");
        });
        const CueId next = r.memo("2");
        r.build();
        r.clock.advance(2s);
        test::LogCapture log;
        r.engine->start(a);
        // Réglages réellement joués, dans le journal (P3-1 : « Lectures » impossible à retrouver).
        QVERIFY2(log.contains(QStringLiteral("cueba.engine"),
                              QStringLiteral("Cue « 1 Ambiance » : lecture de « /media/ambiance.wav », lectures 1, niveau -3.0 dB, sortie « Retours »")),
                 qPrintable(log.lines().join(QLatin1Char('\n'))));
        QCOMPARE(r.audio->played.size(), size_t(1));
        const auto& p = *r.audio->played[0];
        QCOMPARE(p.startedAt, r.clock.now());
        QCOMPARE(p.spec.media.absolutePath, QStringLiteral("/media/ambiance.wav"));
        QCOMPARE(p.spec.levelDb, -3.0);
        QCOMPARE(p.spec.output.value, r.retours.toString()); // par identifiant, jamais par nom
        QVERIFY(p.spec.routing.empty());                     // matrice vide : direct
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
        // Le moteur ne connaît que l'identifiant de la sortie : le message donne son nom.
        r.audio->refuse = Error{ErrorCode::NotFound, QStringLiteral("Sortie audio « %1 » non reliée sur cette machine.").arg(r.retours.toString())};
        r.engine->start(a);
        QCOMPARE(r.message(EngineEvent::Type::Error, a), QStringLiteral("Sortie « Retours » non reliée sur cette machine : rien n'a été joué."));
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
        const CueId c = v.audioCue("1", [](Cue& cue) { cue.media.reset(); });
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

        // P3-1 : l'instance préparée est passée en échec pendant l'attente (sortie débranchée) :
        // le GO ne la réutilise pas, il en crée une neuve qui joue.
        Rig f;
        const CueId y = f.audioCue("1");
        f.build();
        f.engine->setPlayhead(y);
        QCOMPARE(f.audio->played.size(), size_t(1));
        f.audio->played[0]->state = PlaybackState::Error;
        f.audio->played[0]->error = Error{ErrorCode::IoError, QStringLiteral("Sortie « razer » perdue (débranchée ou retirée).")};
        f.engine->setPlayhead(y); // la préparation la remplace aussi
        QCOMPARE(f.audio->played.size(), size_t(2));
        QVERIFY(f.audio->played[0]->destroyed);
        f.audio->played[1]->state = PlaybackState::Error;
        QVERIFY(f.engine->go().ok());
        QCOMPARE(f.count(EngineEvent::Type::Error, y), 0);
        QCOMPARE(f.engine->state(y), CueRunState::Running);
        QCOMPARE(f.audio->played[2]->starts, 1);
        QVERIFY(f.audio->played[1]->destroyed);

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
        QVERIFY(b2.addAudioOutput({s.retours, QStringLiteral("Retours"), 2}).ok());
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
