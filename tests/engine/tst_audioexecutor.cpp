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

    void cuesStartedTogetherAreSentAsOneGroup()
    {
        // K47 : les départs d'un même GO (ici 1 en Auto-Continue vers 2) et ceux d'un
        // enchaînement dû au même instant sont faits dans un groupe d'ordres du moteur audio,
        // appliqué d'un bloc par la sortie : même échantillon. Le groupe est toujours refermé.
        Rig r;
        const CueId a = r.audioCue("1", [](Cue& c) { c.continueMode = ContinueMode::AutoContinue; });
        const CueId b = r.audioCue("2", [](Cue& c) { c.continueMode = ContinueMode::AutoFollow; });
        const CueId c = r.audioCue("3");
        r.build();
        r.engine->setPlayhead(a);
        QVERIFY(r.engine->go().ok());
        QCOMPARE(r.engine->state(a), CueRunState::Running);
        QCOMPARE(r.engine->state(b), CueRunState::Running);
        QCOMPARE(r.audio->groupDepth, 0);
        int started = 0;
        for (const auto& p : r.audio->played)
            if (p->starts == 1) {
                ++started;
                QVERIFY(p->startDepth > 0);
                QCOMPARE(p->startedAt, r.audio->played[0]->startedAt);
            }
        QCOMPARE(started, 2);
        // Fin de 2 : 3 part par l'enchaînement, au relevé suivant, lui aussi dans un groupe.
        for (const auto& p : r.audio->played)
            if (p->spec.cue == b)
                p->state = PlaybackState::Ended;
        r.advance(10ms);
        QCOMPARE(r.engine->state(c), CueRunState::Running);
        for (const auto& p : r.audio->played)
            if (p->spec.cue == c && p->starts == 1)
                QVERIFY(p->startDepth > 0);
        QCOMPARE(r.audio->groupDepth, 0);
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

    // --- Étape 6b ---

    void seekGoesToTheRealInstanceAndIsLogged()
    {
        // Le déplacement vise l'instance qui joue (pas une copie), en lecture comme en pause ;
        // le journal note de où à où ; les refus du moteur audio reviennent avec le nom de la cue.
        Rig r;
        const CueId a = r.audioCue("1", [](Cue& c) { c.paramsAs<AudioParams>()->loop.count = 0; });
        r.build();
        LogCapture log;
        QCOMPARE(r.engine->seek(a, 1s).error().message, QStringLiteral("La cue « 1 » ne joue pas : pas de déplacement."));
        r.engine->start(a);
        auto& played = *r.audio->played.back();
        played.positionUs = 12'300'000;
        played.loopIndex = 1;
        QVERIFY(r.engine->seek(a, 90s).ok());
        QCOMPARE(played.seeks, std::vector<MediaTime>{MediaTime(90'000'000)});
        QVERIFY2(log.contains(QStringLiteral("cueba.engine"), QStringLiteral("Cue « 1 » : déplacée de 00:12.3 à 01:30.0, passe 2/∞")),
                 qPrintable(log.lines().join(QLatin1Char('\n'))));
        r.engine->pause(a);
        QVERIFY(log.contains(QStringLiteral("cueba.engine"), QStringLiteral("Cue « 1 » : en pause à 01:30.0, passe 2/∞")));
        QVERIFY(r.engine->seek(a, 10s).ok());
        QVERIFY(log.contains(QStringLiteral("cueba.engine"), QStringLiteral("déplacée de 01:30.0 à 00:10.0, passe 2/∞, en pause")));
        QCOMPARE(r.engine->state(a), CueRunState::Paused);
        played.refuseSeek = Error{ErrorCode::InvalidArgument, QStringLiteral("Position au-delà de la Fin (02:00.0) : pas de déplacement.")};
        QCOMPARE(r.engine->seek(a, 200s).error().message,
                 QStringLiteral("« 1 » : Position au-delà de la Fin (02:00.0) : pas de déplacement."));
        // Une cue sans média : refus clair. Une cue en pré-attente : pas encore commencée.
        Rig m;
        const CueId memo = m.memo("2");
        const CueId waiting = m.audioCue("3", [](Cue& c) { c.preWait = Duration(5s); });
        m.build();
        m.engine->start(memo);
        m.engine->start(waiting);
        QCOMPARE(m.engine->seek(waiting, 1s).error().message,
                 QStringLiteral("La cue « 3 » n'a pas encore commencé (pré-attente) : pas de déplacement."));
        QVERIFY(m.audio->played.empty());
    }

    void positionIsLoggedEveryFiveSecondsWhilePlaying()
    {
        Rig r;
        const CueId a = r.audioCue("1", [](Cue& c) { c.paramsAs<AudioParams>()->loop.count = 3; });
        r.build();
        LogCapture log;
        r.engine->start(a);
        auto& played = *r.audio->played.back();
        const auto positions = [&] {
            int n = 0;
            for (const QString& l : log.lines())
                n += l.contains(QStringLiteral("Cue « 1 » : position ")) ? 1 : 0;
            return n;
        };
        for (int i = 0; i < 499; ++i) // 4,99 s : rien encore
            r.advance(10ms);
        QCOMPARE(positions(), 0);
        played.positionUs = 5'000'000;
        r.advance(10ms);
        QCOMPARE(positions(), 1);
        QVERIFY(log.contains(QStringLiteral("cueba.engine"), QStringLiteral("Cue « 1 » : position 00:05.0, passe 1/3")));
        for (int i = 0; i < 1000; ++i)
            r.advance(10ms);
        QCOMPARE(positions(), 3);
        // En pause : rien n'est noté (les relevés sont suspendus).
        r.engine->pause(a);
        for (int i = 0; i < 1000; ++i)
            r.advance(10ms);
        QCOMPARE(positions(), 3);
    }

    void startAtNeverChangesTheProjectAndKeepsTheOutput()
    {
        // « Lancer à… » : instance neuve chargée à la position (spec.startAt), même sortie et même
        // matrice que la cue ; le projet (et donc le Début) est inchangé ; la tête de lecture ne
        // bouge pas ; refus clairs.
        Rig r;
        const CueId a = r.audioCue("1", [&](Cue& c) {
            auto* p = c.paramsAs<AudioParams>();
            p->in = Duration(2s);
            p->out = Duration(62s);
            p->routing = {{1, 2, -6.0}};
        });
        const CueId memo = r.memo("2");
        r.build();
        const Project before = *std::make_shared<const Project>(r.builder.project());
        r.engine->setPlayhead(memo);
        LogCapture log;
        QVERIFY(r.engine->startAt(a, {Duration(30s), 0}).ok());
        const AudioSourceSpec& spec = r.audio->played.back()->spec;
        QCOMPARE(spec.startAt, std::optional<MediaTime>(MediaTime(30'000'000)));
        QCOMPARE(spec.in, MediaTime(2'000'000)); // Début inchangé
        QCOMPARE(spec.output.value, r.retours.toString());
        QCOMPARE(spec.routing.size(), size_t(1));
        QCOMPARE(spec.routing[0].outputChannel, 1);
        QCOMPARE(r.engine->playhead(), memo);
        QCOMPARE(r.engine->state(a), CueRunState::Running);
        QVERIFY(log.contains(QStringLiteral("cueba.engine"), QStringLiteral("Cue « 1 » : lancée à 00:30.0 (Début enregistré inchangé)")));
        QCOMPARE(r.builder.project(), before);
        QCOMPARE(r.engine->startAt(a, {Duration(1s), 0}).error().message,
                 QStringLiteral("La cue « 1 » est déjà en cours : utilisez « Aller à »."));
        r.engine->stop(a);
        QCOMPARE(r.engine->startAt(a, {Duration(60s), 0}).error().message,
                 QStringLiteral("Position au-delà de la Fin (01:00.0) : rien n'est lancé."));
        QCOMPARE(r.engine->startAt(a, {Duration(-1), 0}).error().message, QStringLiteral("Position avant le Début : rien n'est lancé."));
        QVERIFY(r.engine->startAt(memo, {Duration(1s), 0}).error().message.contains(QStringLiteral("ne concerne que les cues Audio")));
        // Une sortie non reliée : échec comme au GO, jamais de repli, rien n'a été joué.
        r.audio->refuse = Error{ErrorCode::NotFound, QStringLiteral("non reliée")};
        QVERIFY(r.engine->startAt(a, {Duration(1s), 0}).ok()); // déclenchée…
        QCOMPARE(r.message(EngineEvent::Type::Error, a), QStringLiteral("Sortie « Retours » non reliée sur cette machine : rien n'a été joué."));
    }

    void failurePositionIsKeptAndRestartIsNeverAutomatic()
    {
        // Échec (sortie perdue) : la position remise au périphérique est retenue ; rien ne repart
        // de soi-même ; « Relancer à… » repart de là, moins N secondes, borné au Début ; la
        // position est oubliée quand la cue est relancée ou modifiée.
        Rig r;
        const CueId a = r.audioCue("1", [](Cue& c) { c.paramsAs<AudioParams>()->loop.count = 3; });
        r.build();
        LogCapture log;
        QCOMPARE(r.engine->restartAtFailure(a).error().message, QStringLiteral("Aucune position d'échec connue pour « 1 »."));
        r.engine->start(a);
        auto& first = *r.audio->played.back();
        first.positionUs = 83'400'000;
        first.loopIndex = 1;
        first.state = PlaybackState::Error;
        first.error = Error{ErrorCode::IoError, QStringLiteral("Sortie « Razer » perdue (débranchée ou retirée).")};
        r.advance(10ms);
        QCOMPARE(r.engine->state(a), CueRunState::Idle);
        QVERIFY(log.contains(QStringLiteral("cueba.engine"), QStringLiteral("Cue « 1 » : échec à 01:23.4, passe 2/3 (position remise au périphérique)")));
        QCOMPARE(r.engine->failurePoints().at(a), (MediaPoint{Duration(83'400'000), 1}));
        for (int i = 0; i < 300; ++i)
            r.advance(10ms);
        QCOMPARE(r.audio->played.size(), size_t(1)); // jamais de relance automatique
        QVERIFY(r.engine->restartAtFailure(a, Duration(3s)).ok());
        QCOMPARE(r.audio->played.size(), size_t(2));
        QCOMPARE(r.audio->played.back()->spec.startAt, std::optional<MediaTime>(MediaTime(80'400'000)));
        QCOMPARE(r.audio->played.back()->spec.startPass, 1); // même passe : pas de passe en plus
        QVERIFY(r.engine->failurePoints().empty());          // relancée : oubliée
        // Borné au Début.
        auto& second = *r.audio->played.back();
        second.positionUs = 2'000'000;
        second.state = PlaybackState::Error;
        r.advance(10ms);
        QVERIFY(r.engine->restartAtFailure(a, Duration(10s)).ok());
        QCOMPARE(r.audio->played.back()->spec.startAt, std::optional<MediaTime>(MediaTime(0)));
        // Cue modifiée : la position est oubliée ; autre projet : aussi.
        r.audio->played.back()->state = PlaybackState::Error;
        r.advance(10ms);
        QVERIFY(r.engine->failurePoints().count(a));
        // Même projet reconstruit (même identifiant), la cue identique puis modifiée.
        const auto rebuilt = [&](double level) {
            ProjectBuilder b{r.builder.project().id(), QStringLiteral("P"), r.types};
            if (!b.addCueList(r.list, QStringLiteral("L")).ok() || !b.addAudioOutput({r.retours, QStringLiteral("Retours"), 2}).ok())
                qFatal("liste");
            Cue c = *r.builder.project().findCue(a);
            c.paramsAs<AudioParams>()->levelDb = level;
            if (!b.addCue(c, ContainerRef::list(r.list)).ok())
                qFatal("cue");
            return std::make_shared<const Project>(std::move(b).build());
        };
        r.engine->setProject(rebuilt(-3.0)); // cue identique : gardée
        QVERIFY(r.engine->failurePoints().count(a));
        r.engine->setProject(rebuilt(-10.0)); // cue modifiée : oubliée
        QVERIFY(r.engine->failurePoints().empty());
        r.engine->start(a);
        r.audio->played.back()->state = PlaybackState::Error;
        r.advance(10ms);
        QVERIFY(r.engine->failurePoints().count(a));
        Rig other; // autre projet : oubliée
        other.build();
        r.engine->setProject(std::make_shared<const Project>(other.builder.project()));
        QVERIFY(r.engine->failurePoints().empty());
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
