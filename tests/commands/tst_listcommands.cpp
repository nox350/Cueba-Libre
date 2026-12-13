#include "commands/CommandDispatcher.h"
#include "commands/ListCommands.h"
#include "project/ProjectFormat.h"
#include "support/ModelHelpers.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <unordered_set>

using namespace cueba;
using namespace cueba::test;

namespace {

// 1 Groupe [1.1 Mémo, 1.2 Attente] · 2 Mémo · 3 Arrêter(→1.2) · 4 Groupe [4.1 Groupe [4.1.1 Mémo]] · 5 Mémo
struct Fixture {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    CueListId list = CueListId::generate();
    CueId g1, m11, w12, m2, s3, g4, g41, m411, m5;

    Project build()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("Essai"), types);
        if (!b.addCueList(list, QStringLiteral("Liste principale")).ok())
            qFatal("liste");
        const auto L = ContainerRef::list(list);
        g1 = addCue(b, makeCue(*types, cuetype::Group, "1", "Ouverture"), L);
        m11 = addCue(b, makeCue(*types, cuetype::Memo, "1.1", "Note"), ContainerRef::group(g1));
        w12 = addCue(b, makeCue(*types, cuetype::Wait, "1.2", "Pause"), ContainerRef::group(g1));
        m2 = addCue(b, makeCue(*types, cuetype::Memo, "2", "Deux"), L);
        Cue stop = makeCue(*types, cuetype::Stop, "3", "Coupe");
        stop.targets = {w12};
        s3 = addCue(b, std::move(stop), L);
        g4 = addCue(b, makeCue(*types, cuetype::Group, "4"), L);
        g41 = addCue(b, makeCue(*types, cuetype::Group, "4.1"), ContainerRef::group(g4));
        m411 = addCue(b, makeCue(*types, cuetype::Memo, "4.1.1"), ContainerRef::group(g41));
        m5 = addCue(b, makeCue(*types, cuetype::Memo, "5", "Cinq"), L);
        return std::move(b).build();
    }
};

ListEdit must(ListEditResult r)
{
    if (!r.ok())
        qFatal("fabrique : %s", qPrintable(r.error().message));
    return std::move(r).value();
}

std::vector<CueId> rootChildren(const CommandDispatcher& d) { return d.project().cueLists().front().children; }

QByteArray json(const Project& p) { return serializeProject(p, {}); }

// Type de test qui lit les images : défini ici seulement, jamais enregistré dans l'application
// (vérifie que le dépôt passe par le genre du média et non par un type particulier).
struct TestFileParams final : CueParamsBase<TestFileParams> {
    QString path;
    friend bool operator==(const TestFileParams&, const TestFileParams&) = default;
};
class TestFileType final : public ICueType {
public:
    CueTypeId id() const override { return QStringLiteral("test.file"); }
    CueCategory category() const override { return CueCategory::Media; }
    QString displayName() const override { return QStringLiteral("Fichier de test"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<TestFileParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject& o) const override
    {
        auto p = std::make_unique<TestFileParams>();
        p->path = o.value(u"path").toString();
        return std::unique_ptr<CueParams>(std::move(p));
    }
    QJsonObject writeParams(const CueParams& p) const override
    {
        return {{QStringLiteral("path"), static_cast<const TestFileParams&>(p).path}};
    }
    bool acceptsMedia(MediaKind kind) const override { return kind == MediaKind::Image; }
    Result<void> assignMediaFile(Cue& cue, const QString& path) const override
    {
        cue.paramsAs<TestFileParams>()->path = path;
        return {};
    }
};

} // namespace

class TstListCommands : public QObject {
    Q_OBJECT

    // G1 : apply puis revert redonne un JSON identique ; redo redonne l'état modifié.
    void checkRoundTrip(CommandDispatcher& d, ListEdit edit)
    {
        const QByteArray before = json(d.project());
        QVERIFY2(d.execute(std::move(edit.command)).ok(), "execute");
        const QByteArray after = json(d.project());
        QVERIFY(before != after);
        QVERIFY(d.undo().ok());
        QCOMPARE(json(d.project()), before);
        QVERIFY(d.redo().ok());
        QCOMPARE(json(d.project()), after);
        QVERIFY(d.undo().ok());
    }

private slots:
    void everyListEditRoundTrips()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        const Project& p = d.project();
        const auto L = ContainerRef::list(f.list);
        checkRoundTrip(d, must(edit::duplicate(p, {f.g1, f.s3})));
        checkRoundTrip(d, must(edit::group(p, {f.m2, f.m11, f.m5})));
        checkRoundTrip(d, must(edit::ungroup(p, f.g4, ReferencePolicy::Keep)));
        checkRoundTrip(d, must(edit::ungroup(p, f.g1, ReferencePolicy::Clear)));
        checkRoundTrip(d, must(edit::move(p, {f.m2, f.m5}, ContainerRef::group(f.g1), f.w12)));
        checkRoundTrip(d, must(edit::move(p, {f.m411, f.m11}, L, {})));
        checkRoundTrip(d, must(edit::renumber(p, {f.m2, f.s3, f.m5}, 10, 10)));
        checkRoundTrip(d, must(edit::moveUp(p, {f.m2, f.g4})));
        checkRoundTrip(d, must(edit::moveDown(p, {f.g1, f.s3})));
        checkRoundTrip(d, must(edit::intoPreviousGroup(p, {f.m2, f.s3})));
        checkRoundTrip(d, must(edit::outOfGroup(p, {f.m11, f.w12})));
        checkRoundTrip(d, must(edit::colorMany(p, {f.m2, f.g4}, CueColor::Blue)));
        checkRoundTrip(d, must(edit::enabledMany(p, {f.m2, f.m411}, false)));
        checkRoundTrip(d, must(edit::paste(p, extractFragment(p, {f.g4}), ContainerRef::group(f.g1), 1)));
    }

    void duplicateGetsNewIdsAndNumbers()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        ListEdit e = must(edit::duplicate(d.project(), {f.g1, f.s3}));
        QVERIFY(d.execute(std::move(e.command)).ok());
        const Project& p = d.project();
        QCOMPARE(p.cueCount(), size_t(9 + 4));
        QCOMPARE(e.select.size(), size_t(2));
        // Les copies sont placées juste après la dernière cue dupliquée (3), dans l'ordre.
        QCOMPARE(rootChildren(d)[3], e.select[0]);
        QCOMPARE(rootChildren(d)[4], e.select[1]);
        const Cue* groupCopy = p.findCue(e.select[0]);
        const Cue* stopCopy = p.findCue(e.select[1]);
        QVERIFY(groupCopy->id() != f.g1 && stopCopy->id() != f.s3);
        QCOMPARE(groupCopy->name, QStringLiteral("Ouverture"));
        QCOMPARE(groupCopy->children().size(), size_t(2));
        // Cible interne remappée vers la copie de 1.2 ; numéros en conflit remplacés.
        QCOMPARE(stopCopy->targets, std::vector<CueId>{groupCopy->children()[1]});
        QVERIFY(!groupCopy->number.isEmpty() && groupCopy->number.text() != QStringLiteral("1"));
        QVERIFY(!e.notes.isEmpty());
        std::unordered_set<QString> numbers;
        p.forEachCue([&](const Cue& c, int) {
            if (!c.number.isEmpty())
                QVERIFY(numbers.insert(c.number.uniquenessKey()).second);
        });
    }

    void pasteIntoAnotherProject()
    {
        // G2 : cible externe absente → retirée et signalée ; numéros libres conservés.
        Fixture f;
        const Project source = f.build();
        const CueFragment fragment = extractFragment(source, {f.s3, f.m2});
        QCOMPARE(fragment.roots, (std::vector<CueId>{f.m2, f.s3})); // ordre d'affichage
        CommandDispatcher d(ProjectBuilder::createEmpty(QStringLiteral("Autre"), f.types));
        ListEdit e = must(edit::paste(d.project(), fragment, ContainerRef::list(d.project().cueLists().front().id), -1));
        QCOMPARE(e.notes.size(), 1);
        QVERIFY(e.notes.front().contains(QStringLiteral("cible")));
        QVERIFY(d.execute(std::move(e.command)).ok());
        const Cue* stop = d.project().findCue(e.select[1]);
        QVERIFY(stop->targets.empty());
        QCOMPARE(stop->number.text(), QStringLiteral("3"));
        QVERIFY(!d.project().findCue(f.s3));
    }

    void groupDiscontinuousNestedSelection()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        ListEdit e = must(edit::group(d.project(), {f.m5, f.m11, f.m2, f.w12}));
        QVERIFY(d.execute(std::move(e.command)).ok());
        const Project& p = d.project();
        const CueId g = e.select.front();
        // Le groupe prend la place de la première cue dans l'ordre d'affichage (1.1, dans 1).
        QCOMPARE(p.locationOf(g)->parent, ContainerRef::group(f.g1));
        QCOMPARE(p.locationOf(g)->index, 0);
        QCOMPARE(p.findCue(g)->children(), (std::vector<CueId>{f.m11, f.w12, f.m2, f.m5}));
        QCOMPARE(p.findCue(g)->paramsAs<GroupParams>()->mode, GroupMode::Sequential);
        QCOMPARE(rootChildren(d), (std::vector<CueId>{f.g1, f.s3, f.g4}));
        QCOMPARE(p.findCue(f.s3)->targets, std::vector<CueId>{f.w12}); // références préservées
    }

    void ungroupKeepsOrderAndPlace()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        ListEdit e = must(edit::ungroup(d.project(), f.g1, ReferencePolicy::Keep));
        QCOMPARE(e.select, (std::vector<CueId>{f.m11, f.w12}));
        QVERIFY(d.execute(std::move(e.command)).ok());
        QCOMPARE(rootChildren(d), (std::vector<CueId>{f.m11, f.w12, f.m2, f.s3, f.g4, f.m5}));
        QVERIFY(!edit::ungroup(d.project(), f.m2, ReferencePolicy::Keep).ok()); // pas un groupe
    }

    void moveOrdering()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        // [1, 2, 3, 4, 5] : déplacer 1 et 3 à la fin donne [2, 4, 5, 1, 3].
        QVERIFY(d.execute(must(edit::move(d.project(), {f.s3, f.g1}, ContainerRef::list(f.list), {})).command).ok());
        QCOMPARE(rootChildren(d), (std::vector<CueId>{f.m2, f.g4, f.m5, f.g1, f.s3}));
        // Avant une cue du même conteneur : [2, 4, 5, 1, 3] → 5 et 2 avant 1 → [4, 2, 5, 1, 3].
        QVERIFY(d.execute(must(edit::move(d.project(), {f.m5, f.m2}, ContainerRef::list(f.list), f.g1)).command).ok());
        QCOMPARE(rootChildren(d), (std::vector<CueId>{f.g4, f.m2, f.m5, f.g1, f.s3}));
        // Repère faisant partie des cues déplacées : la suivante restante est prise.
        QVERIFY(d.execute(must(edit::move(d.project(), {f.g4, f.m2}, ContainerRef::list(f.list), f.m2)).command).ok());
        QCOMPARE(rootChildren(d), (std::vector<CueId>{f.g4, f.m2, f.m5, f.g1, f.s3}));
        // Dans un groupe, et refus d'un groupe dans son propre descendant.
        QVERIFY(d.execute(must(edit::move(d.project(), {f.m2}, ContainerRef::group(f.g1), f.w12)).command).ok());
        QCOMPARE(d.project().findCue(f.g1)->children(), (std::vector<CueId>{f.m11, f.m2, f.w12}));
        auto cycle = edit::move(d.project(), {f.g4}, ContainerRef::group(f.g41), {});
        QVERIFY(!cycle.ok());
        QCOMPARE(cycle.error().code, ErrorCode::CycleDetected);
    }

    void renumberWithPermutationAndConflicts()
    {
        // G3 : 1, 2, 3, 4, 5 → 2, 3, 4, 5, 6 passe malgré les collisions transitoires.
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(d.execute(must(edit::renumber(d.project(), {f.m5, f.s3, f.m2, f.g4, f.g1}, 2, 1)).command).ok());
        const Project& p = d.project();
        QCOMPARE(p.findCue(f.g1)->number.text(), QStringLiteral("2"));
        QCOMPARE(p.findCue(f.m2)->number.text(), QStringLiteral("3"));
        QCOMPARE(p.findCue(f.s3)->number.text(), QStringLiteral("4"));
        QCOMPARE(p.findCue(f.g4)->number.text(), QStringLiteral("5"));
        QCOMPARE(p.findCue(f.m5)->number.text(), QStringLiteral("6"));
        QCOMPARE(p.findCue(f.m11)->number.text(), QStringLiteral("1.1")); // non sélectionnée
        // Permutation inverse (2..6 → 1..5), puis annulation : tout revient.
        QVERIFY(d.execute(must(edit::renumber(d.project(), {f.g1, f.m2, f.s3, f.g4, f.m5}, 1, 1)).command).ok());
        QCOMPARE(d.project().findCue(f.m5)->number.text(), QStringLiteral("5"));
        QVERIFY(d.undo().ok());
        QCOMPARE(d.project().findCue(f.m5)->number.text(), QStringLiteral("6"));
    }

    void renumberRefusesOutsideConflict()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        const QByteArray before = json(d.project());
        auto r = d.execute(must(edit::renumber(d.project(), {f.m2}, 4, 1)).command);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, ErrorCode::AlreadyExists);
        QVERIFY(r.error().message.contains(QStringLiteral("« 4 »")));
        QCOMPARE(json(d.project()), before);
        QVERIFY(!edit::renumber(d.project(), {f.m2}, -1, 1).ok());
        QVERIFY(!edit::renumber(d.project(), {f.m2}, 1, 0).ok());
    }

    void nextNumberUsesIncrement()
    {
        Fixture f;
        const Project p = f.build(); // plus grand numéro entier : 5
        QCOMPARE(nextFreeNumber(p).text(), QStringLiteral("6"));
        QCOMPARE(nextFreeNumber(p, 10).text(), QStringLiteral("15"));
        QCOMPARE(nextFreeNumber(ProjectBuilder::createEmpty(QStringLiteral("Vide"), f.types), 10).text(), QStringLiteral("10"));
    }

    void noChangeIsRefused()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(!edit::colorMany(d.project(), {f.m2}, CueColor::None).ok());
        QVERIFY(!edit::enabledMany(d.project(), {f.m2}, true).ok());
        QVERIFY(!edit::duplicate(d.project(), {}).ok());
        QVERIFY(!edit::group(d.project(), {CueId::generate()}).ok());
    }

    void fragmentSerialization()
    {
        Fixture f;
        Project p = f.build();
        const CueFragment fragment = extractFragment(p, {f.g4, f.s3});
        const QByteArray data = serializeCueFragment(fragment, *f.types, {});
        auto back = deserializeCueFragment(data, *f.types, {});
        QVERIFY2(back.ok(), back.ok() ? "" : qPrintable(back.error().message));
        QCOMPARE(back.value().roots, fragment.roots);
        QCOMPARE(back.value().nodes.size(), fragment.nodes.size());
        for (size_t i = 0; i < fragment.nodes.size(); ++i) {
            QVERIFY(back.value().nodes[i].cue == fragment.nodes[i].cue);
            QCOMPARE(back.value().nodes[i].children, fragment.nodes[i].children);
        }

        QJsonObject root = QJsonDocument::fromJson(data).object();
        auto refused = [&](const QByteArray& bytes) { return !deserializeCueFragment(bytes, *f.types, {}).ok(); };
        QVERIFY(refused("pas du json"));
        QVERIFY(refused(serializeProject(p, {}))); // un projet n'est pas un fragment
        QJsonObject future = root;
        future.insert(QStringLiteral("formatVersion"), kFragmentFormatVersion + 1);
        QCOMPARE(deserializeCueFragment(QJsonDocument(future).toJson(), *f.types, {}).error().code,
                 ErrorCode::UnsupportedVersion);
        QJsonObject orphan = root;
        QJsonArray cues = orphan.value(u"cues").toArray();
        cues.append(QJsonObject{{"id", CueId::generate().toString()}, {"type", "memo"}, {"number", "9"}});
        orphan.insert(QStringLiteral("cues"), cues);
        QVERIFY(refused(QJsonDocument(orphan).toJson()));
        QJsonObject missing = root;
        missing.insert(QStringLiteral("roots"), QJsonArray{CueId::generate().toString()});
        QVERIFY(refused(QJsonDocument(missing).toJson()));
    }

    void createFromFilesRefusedForUnreadKinds()
    {
        // Registre réel : la vidéo et l'image ne sont lues par aucun type (phase 4) ; refus
        // explicite avec le nom du fichier, rien n'est créé.
        Fixture f;
        CommandDispatcher d(f.build());
        auto r = edit::createFromFiles(d.project(),
                                       {{QStringLiteral("/tmp/musique.wav"), MediaKind::Audio},
                                        {QStringLiteral("/tmp/film.mp4"), MediaKind::Video}},
                                       FileDropLayout::Independent, ContainerRef::list(f.list), f.m2);
        QVERIFY(!r.ok());
        QVERIFY(r.error().message.contains(QStringLiteral("film.mp4")));
        QVERIFY(!r.error().message.contains(QStringLiteral("musique.wav")));
        QVERIFY(r.error().message.contains(QStringLiteral("rien n'a été créé")));
        QVERIFY(!edit::createFromFiles(d.project(), {}, FileDropLayout::Independent, ContainerRef::list(f.list), {}).ok());
        // Emplacement disparu (groupe supprimé entre l'analyse et la création) : refus clair.
        auto gone = edit::createFromFiles(d.project(), {{QStringLiteral("/tmp/a.wav"), MediaKind::Audio}},
                                          FileDropLayout::Independent, ContainerRef::group(CueId::generate()), {});
        QVERIFY(!gone.ok());
        QVERIFY(gone.error().message.contains(QStringLiteral("n'existe plus")));
    }

    void createFromFilesLayouts()
    {
        // Trois dispositions (le quatrième choix, « dans le groupe sélectionné », est une
        // disposition indépendante dont l'emplacement est ce groupe) ; une seule étape
        // d'annulation chacune ; type de test qui lit les images.
        Fixture f;
        QVERIFY(f.types->add(std::make_unique<TestFileType>()).ok());
        CommandDispatcher d(f.build());
        const auto L = ContainerRef::list(f.list);
        const std::vector<edit::DroppedFile> files = {{QStringLiteral("/son/a.png"), MediaKind::Image},
                                                {QStringLiteral("/son/b.png"), MediaKind::Image}};

        // Un fichier refusé : rien n'est créé.
        QVERIFY(!edit::createFromFiles(d.project(), {files[0], {QStringLiteral("/son/c.mp4"), MediaKind::Video}},
                                       FileDropLayout::Independent, L, {})
                     .ok());

        checkRoundTrip(d, must(edit::createFromFiles(d.project(), files, FileDropLayout::Independent, L, f.m2)));
        checkRoundTrip(d, must(edit::createFromFiles(d.project(), files, FileDropLayout::SequentialGroup, L, {})));
        checkRoundTrip(d, must(edit::createFromFiles(d.project(), files, FileDropLayout::ParallelGroup,
                                                     ContainerRef::group(f.g1), f.w12)));

        // Indépendantes, devant 2 : a, b, dans l'ordre, nommées d'après le fichier, numéros libres.
        ListEdit e = must(edit::createFromFiles(d.project(), files, FileDropLayout::Independent, L, f.m2));
        QCOMPARE(e.select.size(), size_t(2));
        QVERIFY(d.execute(std::move(e.command)).ok());
        auto roots = rootChildren(d);
        QCOMPARE(roots[1], e.select[0]);
        QCOMPARE(roots[2], e.select[1]);
        QCOMPARE(roots[3], f.m2);
        const Cue* a = d.project().findCue(e.select[0]);
        QCOMPARE(a->name, QStringLiteral("a"));
        QCOMPARE(a->paramsAs<TestFileParams>()->path, files[0].path);
        QCOMPARE(a->number.text(), QStringLiteral("6"));
        QCOMPARE(d.project().findCue(e.select[1])->number.text(), QStringLiteral("7"));
        QVERIFY(d.undo().ok());

        // Groupe parallèle dans le groupe 1, devant 1.2.
        e = must(edit::createFromFiles(d.project(), files, FileDropLayout::ParallelGroup, ContainerRef::group(f.g1), f.w12));
        QVERIFY(d.execute(std::move(e.command)).ok());
        const Cue* g = d.project().findCue(e.select.front());
        QCOMPARE(g->paramsAs<GroupParams>()->mode, GroupMode::Parallel);
        QCOMPARE(g->children().size(), size_t(2));
        QCOMPARE(d.project().findCue(f.g1)->children()[1], g->id());
        QVERIFY(d.undo().ok());

        // Quatrième choix : à la fin d'un groupe existant (le groupe 1).
        e = must(edit::createFromFiles(d.project(), files, FileDropLayout::Independent, ContainerRef::group(f.g1), {}));
        QVERIFY(d.execute(std::move(e.command)).ok());
        QCOMPARE(d.project().findCue(f.g1)->children().size(), size_t(4));
        QCOMPARE(d.project().findCue(f.g1)->children()[3], e.select[1]);
        QVERIFY(d.undo().ok());

        // Mode Spectacle : la commande est refusée.
        d.setMode(AppMode::Show);
        const QByteArray before = json(d.project());
        auto refused = d.execute(must(edit::createFromFiles(d.project(), files, FileDropLayout::Independent, L, {})).command);
        QCOMPARE(refused.error().code, ErrorCode::LockedInShowMode);
        QCOMPARE(json(d.project()), before);
    }

    void createAudioCuesFromFiles()
    {
        // Le vrai type Audio : média de la cue, nom tiré du fichier (accents, espaces, apostrophe),
        // tri naturel par nom (2 avant 10), une seule annulation pour tout le dépôt.
        Fixture f;
        CommandDispatcher d(f.build());
        const std::vector<edit::DroppedFile> files = {{QStringLiteral("/sons/10 Final.wav"), MediaKind::Audio},
                                                {QStringLiteral("/sons/Forêt d'été 2.flac"), MediaKind::Audio},
                                                {QStringLiteral("/sons/2 Ouverture.mp3"), MediaKind::Audio}};
        ListEdit e = must(edit::createFromFiles(d.project(), files, FileDropLayout::SequentialGroup,
                                                ContainerRef::list(f.list), {}));
        QVERIFY(d.execute(std::move(e.command)).ok());
        const Cue* g = d.project().findCue(e.select.front());
        QCOMPARE(g->paramsAs<GroupParams>()->mode, GroupMode::Sequential);
        QStringList names, paths;
        for (const CueId& id : g->children()) {
            const Cue* c = d.project().findCue(id);
            QCOMPARE(c->type(), cuetype::Audio);
            names << c->name;
            paths << mediaPath(*c);
        }
        QCOMPARE(names, (QStringList{QStringLiteral("2 Ouverture"), QStringLiteral("10 Final"), QStringLiteral("Forêt d'été 2")}));
        QCOMPARE(paths[2], QStringLiteral("/sons/Forêt d'été 2.flac"));
        QCOMPARE(d.undoText(), QStringLiteral("Déposer 3 fichiers"));
        const CueId groupId = g->id(); // g n'est plus valable après l'annulation
        QVERIFY(d.undo().ok()); // une seule annulation : tout disparaît
        QVERIFY(!d.project().findCue(groupId));
        QVERIFY(!d.canUndo());
    }

    void relinkMediaInOneStep()
    {
        Fixture f;
        auto types = f.types;
        CommandDispatcher d(f.build());
        // Deux cues Audio dont les fichiers sont à relier.
        ListEdit e = must(edit::createFromFiles(d.project(),
                                                {{QStringLiteral("/ancien/a.wav"), MediaKind::Audio},
                                                 {QStringLiteral("/ancien/b.wav"), MediaKind::Audio}},
                                                FileDropLayout::Independent, ContainerRef::list(f.list), {}));
        QVERIFY(d.execute(std::move(e.command)).ok());
        const CueId a = e.select[0], b = e.select[1];
        QVERIFY(d.execute(edit::name(d.project(), b, QStringLiteral("Nom à la main")).value()).ok());
        ListEdit r = must(edit::relinkMedia(d.project(), {{a, QStringLiteral("/nouveau/a.wav")}, {b, QStringLiteral("/nouveau/b.wav")}}));
        QVERIFY(d.execute(std::move(r.command)).ok());
        QCOMPARE(mediaPath(*d.project().findCue(a)), QStringLiteral("/nouveau/a.wav"));
        QCOMPARE(d.project().findCue(b)->name, QStringLiteral("Nom à la main")); // le nom ne change pas
        QCOMPARE(d.undoText(), QStringLiteral("Relier 2 fichiers"));
        QVERIFY(d.undo().ok()); // une seule annulation
        QCOMPARE(mediaPath(*d.project().findCue(a)), QStringLiteral("/ancien/a.wav"));
        QCOMPARE(mediaPath(*d.project().findCue(b)), QStringLiteral("/ancien/b.wav"));
        QVERIFY(!edit::relinkMedia(d.project(), {{CueId::generate(), QStringLiteral("/x.wav")}}).ok()); // cue disparue
        d.setMode(AppMode::Show);
        QCOMPARE(d.execute(must(edit::relinkMedia(d.project(), {{a, QStringLiteral("/n/a.wav")}})).command).error().code,
                 ErrorCode::LockedInShowMode);
    }

    void moveNotesParallelContext()
    {
        // Auto-Continue / Auto-Follow : remarque en entrant dans un groupe parallèle et en en sortant.
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(d.execute(must(edit::move(d.project(), {f.g41}, ContainerRef::list(f.list), {})).command).ok());
        QVERIFY(d.execute(edit::groupMode(d.project(), f.g4, GroupMode::Parallel).value()).ok());
        QVERIFY(d.execute(edit::continueMode(d.project(), f.m2, ContinueMode::AutoContinue).value()).ok());
        ListEdit in = must(edit::move(d.project(), {f.m2, f.m5}, ContainerRef::group(f.g4), {}));
        QCOMPARE(in.notes.size(), 1); // 5 n'a pas d'enchaînement
        QVERIFY(in.notes[0].contains(QStringLiteral("« 2 Deux »")));
        QVERIFY(in.notes[0].contains(QStringLiteral("« lancer la suivante pendant celle-ci » est ignoré")));
        QVERIFY(d.execute(std::move(in.command)).ok());
        QVERIFY(must(edit::move(d.project(), {f.m2}, ContainerRef::group(f.g4), {})).notes.isEmpty()); // même contexte
        ListEdit out = must(edit::move(d.project(), {f.m2}, ContainerRef::group(f.g1), {}));
        QCOMPARE(out.notes.size(), 1);
        QVERIFY(out.notes[0].contains(QStringLiteral("s'applique de nouveau")));
        QVERIFY(must(edit::move(d.project(), {f.m5}, ContainerRef::group(f.g1), {})).notes.isEmpty());
    }

    void moveUpAndDown()
    {
        // Racines : 1 [1.1, 1.2] · 2 · 3 · 4 [4.1 [4.1.1]] · 5
        Fixture f;
        const Project p = f.build();
        const auto run = [&](const std::function<ListEditResult(const Project&)>& make) {
            CommandDispatcher d(p);
            ListEdit e = must(make(d.project()));
            const std::vector<CueId> select = e.select;
            if (!d.execute(std::move(e.command)).ok())
                qFatal("execute");
            if (d.undoText() != QStringLiteral("Monter") && d.undoText() != QStringLiteral("Descendre"))
                qFatal("une seule étape d'annulation attendue");
            return std::make_pair(rootChildren(d), select);
        };
        using V = std::vector<CueId>;
        // Une cue ; une suite contiguë ; une sélection discontinue.
        QCOMPARE(run([&](const Project& q) { return edit::moveUp(q, {f.s3}); }).first, (V{f.g1, f.s3, f.m2, f.g4, f.m5}));
        QCOMPARE(run([&](const Project& q) { return edit::moveUp(q, {f.s3, f.m2}); }).first,
                 (V{f.m2, f.s3, f.g1, f.g4, f.m5}));
        QCOMPARE(run([&](const Project& q) { return edit::moveUp(q, {f.m2, f.g4}); }).first,
                 (V{f.m2, f.g1, f.g4, f.s3, f.m5}));
        QCOMPARE(run([&](const Project& q) { return edit::moveDown(q, {f.g1, f.s3}); }).first,
                 (V{f.m2, f.g1, f.g4, f.s3, f.m5}));
        QCOMPARE(run([&](const Project& q) { return edit::moveDown(q, {f.m2, f.g4}); }).first,
                 (V{f.g1, f.s3, f.m2, f.m5, f.g4}));
        // Au bord : la suite du haut reste, l'autre monte ; sélection conservée, ordre d'affichage.
        const auto edge = run([&](const Project& q) { return edit::moveUp(q, {f.s3, f.g1}); });
        QCOMPARE(edge.first, (V{f.g1, f.s3, f.m2, f.g4, f.m5}));
        QCOMPARE(edge.second, (V{f.g1, f.s3}));
        // Dans un groupe.
        {
            CommandDispatcher d(p);
            QVERIFY(d.execute(must(edit::moveUp(d.project(), {f.w12})).command).ok());
            QCOMPARE(d.project().findCue(f.g1)->children(), (V{f.w12, f.m11}));
        }
        // Voisine masquée sautée (2 et 3 masquées).
        const edit::CueVisibility visible = [&](CueId c) { return c != f.m2 && c != f.s3; };
        QCOMPARE(run([&](const Project& q) { return edit::moveUp(q, {f.g4}, visible); }).first,
                 (V{f.g4, f.g1, f.m2, f.s3, f.m5}));
        QCOMPARE(run([&](const Project& q) { return edit::moveDown(q, {f.g1}, visible); }).first,
                 (V{f.m2, f.s3, f.g4, f.g1, f.m5}));

        // Refus : déjà en haut / en bas, conteneurs différents, rien de sélectionné.
        QVERIFY(edit::moveUp(p, {f.g1}).error().message.contains(QStringLiteral("en haut")));
        QVERIFY(!edit::moveUp(p, {f.g1, f.m2}).ok());
        QVERIFY(edit::moveDown(p, {f.m5}).error().message.contains(QStringLiteral("en bas")));
        QVERIFY(edit::moveUp(p, {f.m11, f.m2}).error().message.contains(QStringLiteral("même groupe")));
        QVERIFY(!edit::moveDown(p, {}).ok());
        // Une cue et son groupe : seul le groupe compte.
        QCOMPARE(run([&](const Project& q) { return edit::moveDown(q, {f.g1, f.m11}); }).first,
                 (V{f.m2, f.g1, f.s3, f.g4, f.m5}));
    }

    void enterAndLeaveGroup()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        using V = std::vector<CueId>;
        // Entrer : à la fin du groupe qui précède ; sortir : juste après le groupe.
        ListEdit in = must(edit::intoPreviousGroup(d.project(), {f.s3, f.m2}));
        QCOMPARE(in.select, (V{f.m2, f.s3}));
        QVERIFY(d.execute(std::move(in.command)).ok());
        QCOMPARE(d.project().findCue(f.g1)->children(), (V{f.m11, f.w12, f.m2, f.s3}));
        QVERIFY(d.execute(must(edit::outOfGroup(d.project(), {f.m2, f.s3})).command).ok());
        QCOMPARE(rootChildren(d), (V{f.g1, f.m2, f.s3, f.g4, f.m5}));
        QVERIFY(d.execute(must(edit::outOfGroup(d.project(), {f.m411})).command).ok());
        QCOMPARE(d.project().findCue(f.g4)->children(), (V{f.g41, f.m411}));
        QVERIFY(d.execute(must(edit::intoPreviousGroup(d.project(), {f.m411})).command).ok());
        QCOMPARE(d.project().findCue(f.g41)->children(), V{f.m411});

        // Refus : la cue qui précède n'est pas un groupe, aucune ne précède, pas dans un groupe.
        QVERIFY(edit::intoPreviousGroup(d.project(), {f.s3}).error().message.contains(QStringLiteral("pas un groupe")));
        QVERIFY(!edit::intoPreviousGroup(d.project(), {f.g1}).ok());
        QVERIFY(edit::outOfGroup(d.project(), {f.m2}).error().message.contains(QStringLiteral("pas dans un groupe")));
        QVERIFY(!edit::outOfGroup(d.project(), {f.m11, f.m2}).ok());
        // Avec un filtre : le groupe visible qui précède (2 masquée).
        const edit::CueVisibility visible = [&](CueId c) { return c != f.m2; };
        QVERIFY(d.execute(must(edit::intoPreviousGroup(d.project(), {f.s3}, visible)).command).ok());
        QCOMPARE(d.project().findCue(f.g1)->children(), (V{f.m11, f.w12, f.s3}));

        // Remarque R7 en entrant dans un groupe parallèle.
        QVERIFY(d.execute(edit::groupMode(d.project(), f.g4, GroupMode::Parallel).value()).ok());
        QVERIFY(d.execute(edit::continueMode(d.project(), f.m5, ContinueMode::AutoFollow).value()).ok());
        ListEdit note = must(edit::intoPreviousGroup(d.project(), {f.m5}));
        QCOMPARE(note.notes.size(), 1);
        QVERIFY(note.notes[0].contains(QStringLiteral("« lancer la suivante à la fin de celle-ci » est ignoré")));
    }

    void showModeRefusesListEdits()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        d.setMode(AppMode::Show);
        const QByteArray before = json(d.project());
        std::vector<ListEditResult> edits;
        edits.push_back(edit::group(d.project(), {f.m2}));
        edits.push_back(edit::duplicate(d.project(), {f.m2}));
        edits.push_back(edit::renumber(d.project(), {f.m2}, 50, 1));
        edits.push_back(edit::ungroup(d.project(), f.g1, ReferencePolicy::Keep));
        edits.push_back(edit::moveUp(d.project(), {f.m2}));
        edits.push_back(edit::moveDown(d.project(), {f.m2}));
        edits.push_back(edit::intoPreviousGroup(d.project(), {f.m2}));
        edits.push_back(edit::outOfGroup(d.project(), {f.m11}));
        for (auto& r : edits) {
            QVERIFY(r.ok());
            auto refused = d.execute(std::move(r).value().command);
            QVERIFY(!refused.ok());
            QCOMPARE(refused.error().code, ErrorCode::LockedInShowMode);
        }
        QCOMPARE(json(d.project()), before);
    }
};

QTEST_GUILESS_MAIN(TstListCommands)
#include "tst_listcommands.moc"
