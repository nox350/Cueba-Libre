#include "model/BuiltinCueTypes.h"
#include "model/Continuation.h"
#include "model/ModelMutator.h"
#include "model/Validation.h"
#include "support/ModelHelpers.h"

#include <QJsonDocument>
#include <QtTest>

#include <type_traits>

using namespace cueba;
using namespace cueba::test;

namespace {

// Type de cue défini uniquement dans les tests (critère A9 : extensibilité sans toucher au cœur).
struct CounterParams final : CueParamsBase<CounterParams> {
    int step = 1;
    friend bool operator==(const CounterParams&, const CounterParams&) = default;
};
class CounterType final : public ICueType {
public:
    CueTypeId id() const override { return QStringLiteral("test.counter"); }
    CueCategory category() const override { return CueCategory::Control; }
    QString displayName() const override { return QStringLiteral("Compteur (test)"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<CounterParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject& j) const override
    {
        auto p = std::make_unique<CounterParams>();
        p->step = j.value(u"step").toInt(1);
        return std::unique_ptr<CueParams>(std::move(p));
    }
    QJsonObject writeParams(const CueParams& p) const override
    {
        return {{QStringLiteral("step"), static_cast<const CounterParams&>(p).step}};
    }
};

bool hasIssue(const std::vector<ValidationIssue>& issues, CueId cue, IssueKind kind, IssueSeverity sev)
{
    for (const auto& i : issues)
        if (i.cue == cue && i.kind == kind && i.severity == sev)
            return true;
    return false;
}

} // namespace

class TstModel : public QObject {
    Q_OBJECT
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();

private slots:
    void mutatorIsNotPubliclyConstructible()
    {
        // Critère B1 : seul CommandDispatcher (ou ProjectBuilder) peut obtenir un ModelMutator.
        static_assert(!std::is_constructible_v<ModelMutator, Project&>);
        static_assert(!std::is_copy_assignable_v<Project>);
        static_assert(!std::is_move_assignable_v<Project>);
        QVERIFY(true);
    }

    void builtinTypesRegistered()
    {
        for (const auto& id : {cuetype::Memo, cuetype::Wait, cuetype::Group, cuetype::Start, cuetype::Stop, cuetype::Audio})
            QVERIFY2(types->find(id), qPrintable(id));
        QVERIFY(types->find(cuetype::Group)->isContainer());
        QVERIFY(types->find(cuetype::Start)->triggersTargets());
        QVERIFY(!types->find(cuetype::Stop)->triggersTargets());
        QVERIFY(!types->find(QStringLiteral("video")));
    }

    void audioParamsDefaultsAndValidation()
    {
        // Cue Audio (phase 3) : valeurs par défaut, refus des valeurs invalides, validation sans disque.
        const ICueType* audio = types->find(cuetype::Audio);
        QVERIFY(audio);
        QCOMPARE(audio->category(), CueCategory::Media);
        Cue c = makeCue(*types, cuetype::Audio, "1", "Ambiance");
        const auto* p = c.paramsAs<AudioParams>();
        QVERIFY(!c.media && p->levelDb == 0.0 && p->loop.count == 1 && !p->out);
        QVERIFY(p->output.isNull() && p->routing.empty()); // sortie choisie à la création dans un projet
        QCOMPARE(p->fadeShape, AudioFadeShape::EqualPower);

        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const AudioOutputDef out{AudioOutputDefId::generate(), QStringLiteral("Façade"), 2};
        QVERIFY(b.addAudioOutput(out).ok());
        const CueId empty = addCue(b, makeCue(*types, cuetype::Audio, "1"), ContainerRef::list(list)); // ni fichier ni sortie
        Cue bad = makeCue(*types, cuetype::Audio, "2");
        bad.media = MediaRef{QStringLiteral("/n/importe/ou.wav"), std::nullopt, std::nullopt}; // absent : pas une erreur de validation
        bad.paramsAs<AudioParams>()->in = Duration(2000000);
        bad.paramsAs<AudioParams>()->out = Duration(1000000);
        bad.paramsAs<AudioParams>()->balance = 1.5;
        bad.paramsAs<AudioParams>()->output = out.id;
        const CueId badId = addCue(b, std::move(bad), ContainerRef::list(list));
        Cue ok = makeCue(*types, cuetype::Audio, "3");
        ok.media = MediaRef{QStringLiteral("/n/importe/ou.wav"), std::nullopt, std::nullopt};
        ok.paramsAs<AudioParams>()->output = out.id;
        ok.paramsAs<AudioParams>()->routing = {{1, 2, -60.0}, {2, 1, 6.0}};
        const CueId okId = addCue(b, std::move(ok), ContainerRef::list(list));
        const Project project = std::move(b).build();
        const auto messages = [&](CueId id) {
            QStringList m;
            for (const auto& i : validateCue(project, *project.findCue(id)))
                m << i.message;
            return m;
        };
        QVERIFY(messages(empty).join(QLatin1Char(' ')).contains(QStringLiteral("pas de fichier audio")));
        QVERIFY(messages(empty).join(QLatin1Char(' ')).contains(QStringLiteral("pas de sortie audio")));
        QCOMPARE(messages(badId).size(), 2); // fin avant début, balance hors limites
        QVERIFY(messages(okId).isEmpty());

        for (const char* json : {R"({"fadeShape":"carré"})", R"({"loops":-1})", R"({"in":-5})", R"({"out":"x"})"})
            QVERIFY2(!audio->readParams(QJsonDocument::fromJson(json).object()).ok(), json);
    }

    void duplicateTypeRefused()
    {
        CueTypeRegistry r;
        QVERIFY(registerBuiltinCueTypes(r).ok());
        QVERIFY(!registerBuiltinCueTypes(r).ok());
    }

    void createCueGivesFreshIdAndDefaults()
    {
        const Cue a = makeCue(*types, cuetype::Wait);
        const Cue b = makeCue(*types, cuetype::Wait);
        QVERIFY(a.id() != b.id());
        QVERIFY(a.paramsAs<WaitParams>());
        QCOMPARE(a.paramsAs<WaitParams>()->duration, Duration(0));
        QVERIFY(a.enabled);
        QVERIFY(!types->createCue(QStringLiteral("inconnu")).ok());
    }

    void cueCopyIsDeep()
    {
        Cue a = makeCue(*types, cuetype::Wait, QStringLiteral("1"), QStringLiteral("A"));
        Cue b = a;
        QCOMPARE(a, b);
        b.paramsAs<WaitParams>()->duration = Duration(5);
        QCOMPARE(a.paramsAs<WaitParams>()->duration, Duration(0));
        QVERIFY(!(a == b));
    }

    void emptyProjectHasMainList()
    {
        const Project p = ProjectBuilder::createEmpty(QStringLiteral("Essai"), types);
        QCOMPARE(p.cueLists().size(), size_t(1));
        QCOMPARE(p.cueLists().front().name, QStringLiteral("Liste principale"));
        QCOMPARE(p.cueCount(), size_t(0));
    }

    void nestedGroupsEightLevels()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        ContainerRef parent = ContainerRef::list(list);
        std::vector<CueId> chain;
        for (int depth = 0; depth < 8; ++depth) {
            const CueId g = addCue(b, makeCue(*types, cuetype::Group, QString::number(depth + 1)), parent);
            chain.push_back(g);
            parent = ContainerRef::group(g);
        }
        const CueId leaf = addCue(b, makeCue(*types, cuetype::Memo, QStringLiteral("99")), parent);
        const Project p = std::move(b).build();

        QCOMPARE(p.listOf(leaf), list);
        QVERIFY(p.isAncestorOrSelf(chain.front(), leaf));
        QVERIFY(!p.isAncestorOrSelf(leaf, chain.front()));
        QCOMPARE(p.locationOf(leaf)->parent, ContainerRef::group(chain.back()));
        int maxDepth = -1;
        p.forEachCue([&](const Cue&, int depth) { maxDepth = std::max(maxDepth, depth); });
        QCOMPARE(maxDepth, 8);
    }

    void forEachIsPreorder()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const CueId g = addCue(b, makeCue(*types, cuetype::Group, QStringLiteral("1")), ContainerRef::list(list));
        addCue(b, makeCue(*types, cuetype::Memo, QStringLiteral("1.1")), ContainerRef::group(g));
        addCue(b, makeCue(*types, cuetype::Memo, QStringLiteral("1.2")), ContainerRef::group(g));
        addCue(b, makeCue(*types, cuetype::Memo, QStringLiteral("2")), ContainerRef::list(list));
        const Project p = std::move(b).build();
        QStringList order;
        p.forEachCue([&](const Cue& c, int d) { order << QStringLiteral("%1@%2").arg(c.number.text()).arg(d); });
        QCOMPARE(order, (QStringList{"1@0", "1.1@1", "1.2@1", "2@0"}));
    }

    void duplicateNumberRefusedIgnoringCase()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        addCue(b, makeCue(*types, cuetype::Memo, QStringLiteral("1a"), QStringLiteral("Premier")), ContainerRef::list(list));
        auto r = b.addCue(makeCue(*types, cuetype::Memo, QStringLiteral("1A")), ContainerRef::list(list));
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, ErrorCode::AlreadyExists);
        QVERIFY(r.error().message.contains(QStringLiteral("déjà utilisé")));
        QVERIFY(r.error().message.contains(QStringLiteral("Premier")));
        // Les numéros vides ne sont pas concernés.
        QVERIFY(b.addCue(makeCue(*types, cuetype::Memo), ContainerRef::list(list)).ok());
        QVERIFY(b.addCue(makeCue(*types, cuetype::Memo), ContainerRef::list(list)).ok());
        QCOMPARE(b.project().cueCount(), size_t(3));
    }

    void childUnderNonContainerRefused()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const CueId memo = addCue(b, makeCue(*types, cuetype::Memo), ContainerRef::list(list));
        QVERIFY(!b.addCue(makeCue(*types, cuetype::Memo), ContainerRef::group(memo)).ok());
        QVERIFY(!b.addCue(makeCue(*types, cuetype::Memo), ContainerRef::group(CueId::generate())).ok());
        QVERIFY(!b.addCue(makeCue(*types, cuetype::Memo), ContainerRef::list(CueListId::generate())).ok());
    }

    void invalidTargetIsAnError()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        Cue stop = makeCue(*types, cuetype::Stop, QStringLiteral("1"));
        stop.targets = {CueId::generate()};
        const CueId stopId = addCue(b, std::move(stop), ContainerRef::list(list));
        const CueId start = addCue(b, makeCue(*types, cuetype::Start, QStringLiteral("2")), ContainerRef::list(list));
        const Project p = std::move(b).build();

        const auto issues = validateProject(p);
        QVERIFY(hasIssue(issues, stopId, IssueKind::InvalidTarget, IssueSeverity::Error));
        QVERIFY(hasIssue(issues, start, IssueKind::MissingTarget, IssueSeverity::Warning));
        QVERIFY(hasErrors(validateCue(p, *p.findCue(stopId))));
        QVERIFY(!hasErrors(validateCue(p, *p.findCue(start))));
    }

    void startCycleDetected()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        Cue a = makeCue(*types, cuetype::Start, QStringLiteral("1"), QStringLiteral("A"));
        Cue bb = makeCue(*types, cuetype::Start, QStringLiteral("2"), QStringLiteral("B"));
        a.targets = {bb.id()};
        bb.targets = {a.id()};
        const CueId aId = addCue(b, std::move(a), ContainerRef::list(list));
        const CueId bId = addCue(b, std::move(bb), ContainerRef::list(list));
        addCue(b, makeCue(*types, cuetype::Memo, QStringLiteral("3")), ContainerRef::list(list));
        const Project p = std::move(b).build();

        const auto cycles = findTriggerCycles(p);
        QCOMPARE(cycles.size(), size_t(1));
        QCOMPARE(cycles.front().size(), size_t(2));
        const auto issues = validateProject(p);
        QVERIFY(hasIssue(issues, aId, IssueKind::TriggerCycle, IssueSeverity::Warning));
        QVERIFY(hasIssue(issues, bId, IssueKind::TriggerCycle, IssueSeverity::Warning));
        QVERIFY(!hasErrors(issues)); // une boucle est un avertissement, pas une erreur
    }

    void selfAndGroupCyclesDetected()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        Cue self = makeCue(*types, cuetype::Start, QStringLiteral("1"));
        self.targets = {self.id()};
        addCue(b, std::move(self), ContainerRef::list(list));
        const CueId g = addCue(b, makeCue(*types, cuetype::Group, QStringLiteral("2")), ContainerRef::list(list));
        Cue inner = makeCue(*types, cuetype::Start, QStringLiteral("2.1"));
        inner.targets = {g};
        addCue(b, std::move(inner), ContainerRef::group(g));
        const Project p = std::move(b).build();
        QCOMPARE(findTriggerCycles(p).size(), size_t(2));
    }

    void continueChainCycleDetected()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        Cue m = makeCue(*types, cuetype::Memo, QStringLiteral("1"));
        m.continueMode = ContinueMode::AutoContinue;
        const CueId mId = m.id();
        addCue(b, std::move(m), ContainerRef::list(list));
        Cue s = makeCue(*types, cuetype::Start, QStringLiteral("2"));
        s.targets = {mId};
        addCue(b, std::move(s), ContainerRef::list(list));
        QCOMPARE(findTriggerCycles(b.project()).size(), size_t(1));
    }

    void validProjectHasNoIssues()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const CueId g = addCue(b, makeCue(*types, cuetype::Group, QStringLiteral("1")), ContainerRef::list(list));
        const CueId w = addCue(b, makeCue(*types, cuetype::Wait, QStringLiteral("1.1")), ContainerRef::group(g));
        Cue stop = makeCue(*types, cuetype::Stop, QStringLiteral("2"));
        stop.targets = {w};
        addCue(b, std::move(stop), ContainerRef::list(list));
        Cue start = makeCue(*types, cuetype::Start, QStringLiteral("3"));
        start.targets = {g};
        addCue(b, std::move(start), ContainerRef::list(list));
        QVERIFY(validateProject(b.project()).empty());
        QVERIFY(findTriggerCycles(b.project()).empty());
    }

    void customTypeWithoutCoreChanges()
    {
        auto registry = std::make_shared<CueTypeRegistry>();
        QVERIFY(registerBuiltinCueTypes(*registry).ok());
        QVERIFY(registry->add(std::make_unique<CounterType>()).ok());
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), registry);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const CueId c = addCue(b, makeCue(*registry, QStringLiteral("test.counter"), QStringLiteral("1")),
                               ContainerRef::list(list));
        const Project p = std::move(b).build();
        QVERIFY(p.findCue(c)->paramsAs<CounterParams>());
        QVERIFY(validateProject(p).empty());
    }

    void unknownTypeIsKeptButFlagged()
    {
        auto withCounter = std::make_shared<CueTypeRegistry>();
        QVERIFY(withCounter->add(std::make_unique<CounterType>()).ok());
        const Cue foreign = makeCue(*withCounter, QStringLiteral("test.counter"), QStringLiteral("1"));

        // Projet ouvert avec un registre qui ne connaît pas ce type.
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        Cue kept(foreign.id(), foreign.type(), std::make_unique<UnknownParams>());
        addCue(b, std::move(kept), ContainerRef::list(list));
        const auto issues = validateProject(b.project());
        QVERIFY(hasIssue(issues, foreign.id(), IssueKind::UnknownType, IssueSeverity::Error));
    }

    void autoStartReadsTheEngineRule()
    {
        // 0.3.1 : la colonne « Départ » et l'inspecteur disent comment une cue démarre, selon la
        // règle du moteur (R1 : la sœur précédente qui démarre ; les désactivées sont sautées).
        auto registry = createBuiltinCueTypeRegistry();
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), registry);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const ContainerRef root = ContainerRef::list(list);
        const auto memo = [&](const char* n, ContinueMode m = ContinueMode::DoNotContinue, bool enabled = true) {
            Cue c = makeCue(*registry, cuetype::Memo, QString::fromLatin1(n));
            c.continueMode = m;
            c.enabled = enabled;
            return addCue(b, std::move(c), root);
        };
        const CueId one = memo("1", ContinueMode::AutoContinue);
        const CueId two = memo("2", ContinueMode::AutoFollow);
        const CueId off = memo("3", ContinueMode::DoNotContinue, false); // désactivée : sautée
        const CueId four = memo("4");
        const CueId five = memo("5");
        Cue seq = makeCue(*registry, cuetype::Group, QStringLiteral("6"));
        seq.paramsAs<GroupParams>()->mode = GroupMode::Sequential;
        const CueId group = addCue(b, std::move(seq), root);
        const CueId a = addCue(b, makeCue(*registry, cuetype::Memo, QStringLiteral("6.1")), ContainerRef::group(group));
        const CueId c = addCue(b, makeCue(*registry, cuetype::Memo, QStringLiteral("6.2")), ContainerRef::group(group));
        Cue par = makeCue(*registry, cuetype::Group, QStringLiteral("7"));
        par.paramsAs<GroupParams>()->mode = GroupMode::Parallel;
        const CueId pgroup = addCue(b, std::move(par), root);
        Cue pa = makeCue(*registry, cuetype::Memo, QStringLiteral("7.1"));
        pa.continueMode = ContinueMode::AutoFollow;
        addCue(b, std::move(pa), ContainerRef::group(pgroup));
        const CueId pb = addCue(b, makeCue(*registry, cuetype::Memo, QStringLiteral("7.2")), ContainerRef::group(pgroup));
        const Project& p = b.project();

        QVERIFY(!autoStartOf(p, one));               // première : GO
        QVERIFY(!previousStarter(p, one));
        const auto s2 = autoStartOf(p, two);
        QVERIFY(s2 && s2->from == one && s2->mode == ContinueMode::AutoContinue && !s2->bySequentialGroup);
        QVERIFY(!autoStartOf(p, off));               // désactivée : ne démarre pas
        const auto s4 = autoStartOf(p, four);        // la 3 est sautée : c'est la 2 qui lance la 4
        QVERIFY(s4 && s4->from == two && s4->mode == ContinueMode::AutoFollow);
        QCOMPARE(previousStarter(p, four), std::optional<CueId>(two));
        QVERIFY(!autoStartOf(p, five));              // la 4 attend un GO
        QVERIFY(!autoStartOf(p, a));                 // première du groupe : lancée par le groupe
        const auto sc = autoStartOf(p, c);           // groupe séquentiel : à la fin de la précédente
        QVERIFY(sc && sc->from == a && sc->mode == ContinueMode::AutoFollow && sc->bySequentialGroup);
        QVERIFY(!autoStartOf(p, pb));                // groupe parallèle : toutes ensemble
    }

    void projectCopyAndEquality()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        addCue(b, makeCue(*types, cuetype::Memo, QStringLiteral("1")), ContainerRef::list(list));
        const Project p = std::move(b).build();
        const Project copy = p;
        QVERIFY(p == copy);
    }
};

QTEST_GUILESS_MAIN(TstModel)
#include "tst_model.moc"
