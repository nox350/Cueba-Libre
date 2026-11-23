#include "commands/CommandDispatcher.h"
#include "commands/CueCommands.h"
#include "support/LargeProject.h"
#include "support/LogCapture.h"
#include "support/ModelHelpers.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QtTest>

#include <random>
#include <type_traits>

using namespace cueba;
using namespace cueba::test;
using namespace std::chrono_literals;

namespace {

struct Fixture {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    CueListId list = CueListId::generate();
    CueId g1, m11, w12, m2, s3, g4, g41, m411;

    // 1 Groupe [1.1 Mémo, 1.2 Attente] · 2 Mémo · 3 Arrêter(→1.2) · 4 Groupe [4.1 Groupe [4.1.1 Mémo]]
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
        return std::move(b).build();
    }
};

std::unique_ptr<ICommand> must(edit::CommandResult r)
{
    if (!r.ok())
        qFatal("fabrique de commande : %s", qPrintable(r.error().message));
    return std::move(r).value();
}

} // namespace

class TstCommands : public QObject {
    Q_OBJECT

    // Critère B2 : apply puis revert redonne exactement l'état initial ; redo redonne l'état modifié.
    void checkRoundTrip(CommandDispatcher& d, std::unique_ptr<ICommand> cmd)
    {
        const Project before = d.project();
        QVERIFY2(d.execute(std::move(cmd)).ok(), "execute");
        const Project after = d.project();
        QVERIFY(!(before == after));
        QVERIFY(d.undo().ok());
        QVERIFY(d.project() == before);
        QVERIFY(d.redo().ok());
        QVERIFY(d.project() == after);
        QVERIFY(d.undo().ok());
    }

private slots:
    void audioRegionStartAndEnd()
    {
        // Début et Fin de la zone (étape 6a) : annulables, zone inversée refusée avec message (rien
        // n'est modifié), Fin vide = fin du fichier, refus en Spectacle.
        auto types = createBuiltinCueTypeRegistry();
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const CueId a = addCue(b, makeCue(*types, cuetype::Audio, "1"), ContainerRef::list(list));
        CommandDispatcher d(std::move(b).build());
        const auto params = [&] { return *d.project().findCue(a)->paramsAs<AudioParams>(); };

        QVERIFY(d.execute(must(edit::audioRegionStart(d.project(), a, 500ms))).ok());
        QVERIFY(d.execute(must(edit::audioRegionEnd(d.project(), a, 1500ms))).ok());
        QCOMPARE(params().in, Duration(500ms));
        QCOMPARE(params().out, std::optional<Duration>(1500ms));
        QCOMPARE(d.undoText(), QStringLiteral("Modifier la fin de la zone"));
        // Zone inversée ou vide : refusée, avec message, rien ne change.
        const auto refused = [](const edit::CommandResult& r) {
            return !r.ok() && r.error().message.contains(QStringLiteral("La fin de la zone doit être après son début"));
        };
        QVERIFY(refused(edit::audioRegionEnd(d.project(), a, 500ms)));
        QVERIFY(refused(edit::audioRegionEnd(d.project(), a, 200ms)));
        QVERIFY(refused(edit::audioRegionStart(d.project(), a, 1500ms)));
        QVERIFY(refused(edit::audioRegionStart(d.project(), a, 2s)));
        QVERIFY(!edit::audioRegionStart(d.project(), a, Duration(-1)).ok());
        QCOMPARE(params().out, std::optional<Duration>(1500ms));
        // Fin au-delà du fichier : acceptée (bornée à la lecture, aucun accès au disque ici).
        QVERIFY(d.execute(must(edit::audioRegionEnd(d.project(), a, 3600s))).ok());
        // Fin vide : fin réelle du fichier ; un Début quelconque redevient possible.
        QVERIFY(d.execute(must(edit::audioRegionEnd(d.project(), a, std::nullopt))).ok());
        QVERIFY(!params().out);
        QVERIFY(d.execute(must(edit::audioRegionStart(d.project(), a, 10s))).ok());
        // Annulation, une étape par réglage.
        QVERIFY(d.undo().ok());
        QCOMPARE(params().in, Duration(500ms));
        QVERIFY(d.undo().ok());
        QCOMPARE(params().out, std::optional<Duration>(3600s));
        // Spectacle : refusé dans la logique.
        d.setMode(AppMode::Show);
        const auto r = d.execute(must(edit::audioRegionStart(d.project(), a, 0us)));
        QCOMPARE(r.error().code, ErrorCode::LockedInShowMode);
        QCOMPARE(params().in, Duration(500ms));
        d.setMode(AppMode::Edit);
        Fixture f;
        CommandDispatcher other(f.build());
        QVERIFY(!edit::audioRegionStart(other.project(), f.m2, 1s).ok()); // pas une cue Audio
    }

    void audioFileNameFollowsUntilEditedByHand()
    {
        // Demande B (étape 6a) : le nom suit le fichier tant qu'il n'a pas été modifié à la main ;
        // fichier et nom changent en une seule étape d'annulation ; refusé en Spectacle.
        auto types = createBuiltinCueTypeRegistry();
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        const CueId a = addCue(b, makeCue(*types, cuetype::Audio, "1"), ContainerRef::list(list));
        CommandDispatcher d(std::move(b).build());
        const auto cue = [&] { return d.project().findCue(a); };
        const auto file = [&] { return cue()->paramsAs<AudioParams>()->file; };

        QCOMPARE(edit::nameFromMediaFile(QStringLiteral("/m/Wozzie.mp3")), QStringLiteral("Wozzie"));
        QCOMPARE(edit::nameFromMediaFile(QStringLiteral("/m/piste.01.flac")), QStringLiteral("piste.01")); // dernière extension seulement
        QCOMPARE(edit::nameFromMediaFile(QStringLiteral("/m/sans-extension")), QStringLiteral("sans-extension"));
        QCOMPARE(edit::nameFromMediaFile(QString()), QString());

        // Premier choix : nom vide → nom du fichier ; une seule étape d'annulation. Chaque
        // modification, annulation et rétablissement est journalisé avec son intitulé.
        test::LogCapture log;
        QVERIFY(d.execute(must(edit::audioFile(d.project(), a, QStringLiteral("/m/Wozzie.mp3")))).ok());
        QVERIFY(log.contains(QStringLiteral("cueba.commands"), QStringLiteral("Modification : Choisir le fichier audio")));
        QCOMPARE(cue()->name, QStringLiteral("Wozzie"));
        QCOMPARE(file(), QStringLiteral("/m/Wozzie.mp3"));
        QVERIFY(d.undo().ok());
        QVERIFY(cue()->name.isEmpty());
        QVERIFY(file().isEmpty());
        QVERIFY(!d.canUndo());
        QVERIFY(log.contains(QStringLiteral("cueba.commands"), QStringLiteral("Annulé : Choisir le fichier audio")));
        QVERIFY(d.redo().ok());
        QVERIFY(log.contains(QStringLiteral("cueba.commands"), QStringLiteral("Rétabli : Choisir le fichier audio")));
        QCOMPARE(cue()->name, QStringLiteral("Wozzie"));

        // Changement de fichier : le nom (resté automatique) suit.
        QVERIFY(d.execute(must(edit::audioFile(d.project(), a, QStringLiteral("/m/Pluie.wav")))).ok());
        QCOMPARE(cue()->name, QStringLiteral("Pluie"));
        QVERIFY(d.undo().ok());
        QCOMPARE(cue()->name, QStringLiteral("Wozzie"));
        QCOMPARE(file(), QStringLiteral("/m/Wozzie.mp3"));

        // Nom modifié à la main : il ne suit plus, même après plusieurs changements de fichier.
        QVERIFY(d.execute(must(edit::name(d.project(), a, QStringLiteral("Ambiance du hall")))).ok());
        QVERIFY(d.execute(must(edit::audioFile(d.project(), a, QStringLiteral("/m/Pluie.wav")))).ok());
        QCOMPARE(cue()->name, QStringLiteral("Ambiance du hall"));
        QVERIFY(d.execute(must(edit::audioFile(d.project(), a, QStringLiteral("/m/Orage.wav")))).ok());
        QCOMPARE(cue()->name, QStringLiteral("Ambiance du hall"));
        // Nom effacé à la main : de nouveau automatique au choix suivant.
        QVERIFY(d.execute(must(edit::name(d.project(), a, QString()))).ok());
        QVERIFY(d.execute(must(edit::audioFile(d.project(), a, QStringLiteral("/m/Vent.ogg")))).ok());
        QCOMPARE(cue()->name, QStringLiteral("Vent"));

        // Mode Spectacle : refusé dans la logique, rien ne change.
        const Project before = d.project();
        d.setMode(AppMode::Show);
        auto r = d.execute(must(edit::audioFile(d.project(), a, QStringLiteral("/m/Autre.wav"))));
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, ErrorCode::LockedInShowMode);
        QVERIFY(d.project() == before);
        // Refus pour un autre type de cue.
        d.setMode(AppMode::Edit);
        Fixture f;
        CommandDispatcher other(f.build());
        QVERIFY(!edit::audioFile(other.project(), f.m2, QStringLiteral("/m/x.wav")).ok());
    }

    void projectIsReadOnlyFromOutside()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        static_assert(std::is_const_v<std::remove_reference_t<decltype(d.project())>>);
        static_assert(std::is_same_v<decltype(d.snapshot()), std::shared_ptr<const Project>>);
        QVERIFY(true);
    }

    void everyCommandRoundTrips()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        const Project& p = d.project();
        const auto L = ContainerRef::list(f.list);

        checkRoundTrip(d, std::make_unique<CreateCueCommand>(makeCue(*f.types, cuetype::Memo, "5"), L));
        checkRoundTrip(d, std::make_unique<CreateCueCommand>(makeCue(*f.types, cuetype::Memo), ContainerRef::group(f.g1), 0));
        checkRoundTrip(d, std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.m2}));
        checkRoundTrip(d, std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.g4}));
        checkRoundTrip(d, std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.g1, f.m11, f.m2}));
        checkRoundTrip(d, std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.w12}, ReferencePolicy::Clear));
        checkRoundTrip(d, std::make_unique<MoveCueCommand>(f.m2, ContainerRef::group(f.g41), 0));
        checkRoundTrip(d, std::make_unique<MoveCueCommand>(f.m11, L, -1));
        checkRoundTrip(d, std::make_unique<MoveCueCommand>(f.s3, L, 0));
        checkRoundTrip(d, std::make_unique<RenameProjectCommand>(p.name(), QStringLiteral("Autre")));
        checkRoundTrip(d, must(edit::number(p, f.m2, "2a")));
        checkRoundTrip(d, must(edit::name(p, f.m2, "Nouveau nom")));
        checkRoundTrip(d, must(edit::notes(p, f.m2, "Attendre le noir")));
        checkRoundTrip(d, must(edit::description(p, f.m2, "Description")));
        checkRoundTrip(d, must(edit::color(p, f.m2, CueColor::Red)));
        checkRoundTrip(d, must(edit::enabled(p, f.m2, false)));
        checkRoundTrip(d, must(edit::preWait(p, f.m2, 500ms)));
        checkRoundTrip(d, must(edit::postWait(p, f.m2, 2s)));
        checkRoundTrip(d, must(edit::continueMode(p, f.m2, ContinueMode::AutoFollow)));
        checkRoundTrip(d, must(edit::targets(p, f.s3, {f.m2, f.g1})));
        checkRoundTrip(d, must(edit::waitDuration(p, f.w12, 3s)));
        checkRoundTrip(d, must(edit::groupMode(p, f.g1, GroupMode::Parallel)));
        checkRoundTrip(d, must(edit::groupLoop(p, f.g1, LoopConfig{0})));
    }

    void idsStableOnMoveAndRenumber()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(d.execute(std::make_unique<MoveCueCommand>(f.m11, ContainerRef::list(f.list), 0)).ok());
        QVERIFY(d.execute(must(edit::number(d.project(), f.m11, "0.5"))).ok());
        const Cue* moved = d.project().findCue(f.m11);
        QVERIFY(moved);
        QCOMPARE(moved->id(), f.m11);
        QCOMPARE(moved->number.text(), QStringLiteral("0.5"));
        QCOMPARE(d.project().locationOf(f.m11)->index, 0);
        // La cible de la cue Arrêter suit l'identifiant, pas le numéro.
        QCOMPARE(d.project().findCue(f.s3)->targets, std::vector<CueId>{f.w12});
    }

    void duplicateNumberRefused()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        const Project before = d.project();
        auto r = d.execute(must(edit::number(d.project(), f.m2, "1.1")));
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, ErrorCode::AlreadyExists);
        QVERIFY(r.error().message.contains(QStringLiteral("déjà utilisé")));
        QVERIFY(d.project() == before);
        QVERIFY(!d.canUndo());
        QVERIFY(!edit::number(d.project(), f.m2, "1..2").ok());
    }

    void moveIntoOwnDescendantRefused()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        const Project before = d.project();
        auto r = d.execute(std::make_unique<MoveCueCommand>(f.g4, ContainerRef::group(f.g41), 0));
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, ErrorCode::CycleDetected);
        QVERIFY(!d.execute(std::make_unique<MoveCueCommand>(f.g4, ContainerRef::group(f.g4), 0)).ok());
        QVERIFY(!d.execute(std::make_unique<MoveCueCommand>(f.m2, ContainerRef::group(f.m11), 0)).ok());
        QVERIFY(d.project() == before);
    }

    void moveWithinSameParent()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        // [1, 2, 3, 4] : déplacer 1 en position 2 (après retrait) donne [2, 3, 1, 4].
        QVERIFY(d.execute(std::make_unique<MoveCueCommand>(f.g1, ContainerRef::list(f.list), 2)).ok());
        const auto& children = d.project().cueLists().front().children;
        QCOMPARE(children, (std::vector<CueId>{f.m2, f.s3, f.g1, f.g4}));
        QVERIFY(!d.execute(std::make_unique<MoveCueCommand>(f.g1, ContainerRef::list(f.list), 5)).ok());
    }

    void deleteClearPolicyCleansAndRestoresTargets()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(d.execute(std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.g1}, ReferencePolicy::Clear)).ok());
        QVERIFY(d.project().findCue(f.s3)->targets.empty());
        QVERIFY(!d.project().findCue(f.w12));
        QVERIFY(d.undo().ok());
        QCOMPARE(d.project().findCue(f.s3)->targets, std::vector<CueId>{f.w12});

        QVERIFY(d.execute(std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.g1})).ok());
        QCOMPARE(d.project().findCue(f.s3)->targets, std::vector<CueId>{f.w12}); // Keep : référence cassée conservée
    }

    void deleteRemovesDescendantsAndFreesNumbers()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(d.execute(std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.g4})).ok());
        QVERIFY(!d.project().findCue(f.m411));
        QCOMPARE(d.project().cueCount(), size_t(5));
        // Le numéro 4.1.1 est libéré.
        QVERIFY(d.execute(must(edit::number(d.project(), f.m2, "4.1.1"))).ok());
        QVERIFY(d.undo().ok()); // annule la renumérotation (ordre LIFO : aucun conflit possible)
        QVERIFY(d.undo().ok()); // annule la suppression
        QVERIFY(d.project().findCue(f.m411));
    }

    void randomSequenceUndoRedo()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        std::vector<Project> states{d.project()};
        std::mt19937 rng(2026);
        auto pick = [&](size_t n) { return std::uniform_int_distribution<size_t>(0, n - 1)(rng); };

        int applied = 0;
        int attempts = 0;
        while (applied < 100 && attempts < 2000) {
            ++attempts;
            std::vector<CueId> ids;
            d.project().forEachCue([&](const Cue& c, int) { ids.push_back(c.id()); });
            std::vector<ContainerRef> containers{ContainerRef::list(f.list)};
            for (const CueId& id : ids)
                if (d.project().canContainChildren(ContainerRef::group(id)))
                    containers.push_back(ContainerRef::group(id));

            std::unique_ptr<ICommand> cmd;
            switch (pick(ids.empty() ? 1 : 5)) {
            case 0: {
                const auto type = std::vector<CueTypeId>{cuetype::Memo, cuetype::Group, cuetype::Wait}[pick(3)];
                const ContainerRef target = containers[pick(containers.size())];
                const int size = static_cast<int>(d.project().childrenOf(target)->size());
                cmd = std::make_unique<CreateCueCommand>(makeCue(*f.types, type), target,
                                                         static_cast<int>(pick(size + 1)));
                break;
            }
            case 1:
                cmd = std::make_unique<DeleteCuesCommand>(std::vector<CueId>{ids[pick(ids.size())]},
                                                          pick(2) ? ReferencePolicy::Clear : ReferencePolicy::Keep);
                break;
            case 2: {
                const ContainerRef target = containers[pick(containers.size())];
                const int size = static_cast<int>(d.project().childrenOf(target)->size());
                cmd = std::make_unique<MoveCueCommand>(ids[pick(ids.size())], target, static_cast<int>(pick(size + 1)));
                break;
            }
            case 3: {
                auto r = edit::number(d.project(), ids[pick(ids.size())], QString::number(pick(30)));
                if (r)
                    cmd = std::move(r).value();
                break;
            }
            default: {
                auto r = edit::enabled(d.project(), ids[pick(ids.size())], pick(2) == 0);
                if (r)
                    cmd = std::move(r).value();
                break;
            }
            }
            if (cmd && d.execute(std::move(cmd)).ok()) {
                states.push_back(d.project());
                ++applied;
            }
        }
        QCOMPARE(applied, 100);
        for (int i = applied; i > 0; --i) {
            QVERIFY(d.undo().ok());
            QVERIFY2(d.project() == states[size_t(i - 1)], qPrintable(QString::number(i)));
        }
        QVERIFY(!d.canUndo());
        for (int i = 1; i <= applied; ++i) {
            QVERIFY(d.redo().ok());
            QVERIFY(d.project() == states[size_t(i)]);
        }
    }

    void showModeLocksEverything()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "Avant"))).ok());
        QVERIFY(d.undo().ok());
        d.setMode(AppMode::Show);
        const Project before = d.project();
        const auto L = ContainerRef::list(f.list);

        std::vector<std::unique_ptr<ICommand>> commands;
        commands.push_back(std::make_unique<CreateCueCommand>(makeCue(*f.types, cuetype::Memo), L));
        commands.push_back(std::make_unique<DeleteCuesCommand>(std::vector<CueId>{f.m2}));
        commands.push_back(std::make_unique<MoveCueCommand>(f.m2, L, 0));
        commands.push_back(std::make_unique<RenameProjectCommand>(before.name(), QStringLiteral("X")));
        commands.push_back(must(edit::number(before, f.m2, "9")));
        commands.push_back(must(edit::name(before, f.m2, "X")));
        commands.push_back(must(edit::enabled(before, f.m2, false)));
        commands.push_back(must(edit::preWait(before, f.m2, 1s)));
        commands.push_back(must(edit::targets(before, f.s3, {f.m2})));
        commands.push_back(must(edit::groupMode(before, f.g1, GroupMode::Parallel)));
        for (auto& cmd : commands) {
            auto r = d.execute(std::move(cmd));
            QVERIFY(!r.ok());
            QCOMPARE(r.error().code, ErrorCode::LockedInShowMode);
            QVERIFY(r.error().message.contains(QStringLiteral("Mode Spectacle")));
        }
        QCOMPARE(d.redo().error().code, ErrorCode::LockedInShowMode);
        Fixture other;
        QCOMPARE(d.replaceProject(other.build()).error().code, ErrorCode::LockedInShowMode);
        QVERIFY(d.project() == before);
        QVERIFY(d.canRedo()); // la pile n'a pas été touchée

        d.setMode(AppMode::Edit);
        QVERIFY(d.redo().ok());
        QCOMPARE(d.project().findCue(f.m2)->name, QStringLiteral("Avant"));
        QCOMPARE(d.undo().ok(), true);
        d.setMode(AppMode::Show);
        QCOMPARE(d.undo().error().code, ErrorCode::LockedInShowMode);
    }

    void rehearsalModeAllowsEditing()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        d.setMode(AppMode::Rehearsal);
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "Répétition"))).ok());
    }

    void mergeConsecutiveEdits()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        const QString original = d.project().findCue(f.m2)->name;
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "A"))).ok());
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "AB"))).ok());
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "ABC"))).ok());
        QVERIFY(d.undo().ok());
        QCOMPARE(d.project().findCue(f.m2)->name, original);
        QVERIFY(!d.canUndo());
        // Pas de fusion entre cues différentes ni sans clé.
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "X"))).ok());
        QVERIFY(d.execute(must(edit::name(d.project(), f.m11, "Y"))).ok());
        QVERIFY(d.execute(must(edit::enabled(d.project(), f.m11, false))).ok());
        QVERIFY(d.execute(must(edit::enabled(d.project(), f.m11, true))).ok());
        int steps = 0;
        while (d.canUndo()) {
            QVERIFY(d.undo().ok());
            ++steps;
        }
        QCOMPARE(steps, 4);
    }

    void undoLimit()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        d.setUndoLimit(5);
        for (int i = 0; i < 12; ++i)
            QVERIFY(d.execute(must(edit::enabled(d.project(), f.m2, i % 2 == 0))).ok());
        int steps = 0;
        while (d.canUndo()) {
            QVERIFY(d.undo().ok());
            ++steps;
        }
        QCOMPARE(steps, 5);
    }

    void modifiedFlagTracksSavePoint()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QVERIFY(!d.isModified());
        QVERIFY(d.execute(must(edit::enabled(d.project(), f.m2, false))).ok());
        QVERIFY(d.isModified());
        d.markSaved();
        QVERIFY(!d.isModified());
        QVERIFY(d.undo().ok());
        QVERIFY(d.isModified());
        QVERIFY(d.redo().ok());
        QVERIFY(!d.isModified());
        QVERIFY(d.undo().ok());
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "branche"))).ok());
        QVERIFY(d.isModified());
        QVERIFY(d.undo().ok());
        QVERIFY(d.isModified()); // l'état enregistré n'est plus atteignable
    }

    void undoRedoTextsAndErrors()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QCOMPARE(d.undo().error().code, ErrorCode::InvalidState);
        QCOMPARE(d.redo().error().code, ErrorCode::InvalidState);
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "X"))).ok());
        QCOMPARE(d.undoText(), QStringLiteral("Renommer la cue"));
        QVERIFY(d.undo().ok());
        QCOMPARE(d.redoText(), QStringLiteral("Renommer la cue"));
    }

    void signalsAndSnapshot()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        QSignalSpy changed(&d, &CommandDispatcher::projectChanged);
        QSignalSpy modeChanged(&d, &CommandDispatcher::modeChanged);
        const auto snap1 = d.snapshot();
        QCOMPARE(d.snapshot(), snap1); // mis en cache
        QVERIFY(d.execute(must(edit::name(d.project(), f.m2, "Z"))).ok());
        QCOMPARE(changed.count(), 1);
        const auto snap2 = d.snapshot();
        QVERIFY(snap2 != snap1);
        QCOMPARE(snap1->findCue(f.m2)->name, QStringLiteral("Deux")); // l'ancienne copie est immuable
        QCOMPARE(snap2->findCue(f.m2)->name, QStringLiteral("Z"));
        d.setMode(AppMode::Show);
        d.setMode(AppMode::Show);
        QCOMPARE(modeChanged.count(), 1);
    }

    void invalidFactoryInputs()
    {
        Fixture f;
        CommandDispatcher d(f.build());
        const Project& p = d.project();
        QVERIFY(!edit::name(p, CueId::generate(), "X").ok());
        QVERIFY(!edit::preWait(p, f.m2, -1ms).ok());
        QVERIFY(!edit::waitDuration(p, f.m2, 1s).ok());          // pas une Attente
        QVERIFY(!edit::groupMode(p, f.m2, GroupMode::Parallel).ok());
        QVERIFY(!edit::groupLoop(p, f.g1, LoopConfig{-1}).ok());
        QVERIFY(!edit::targets(p, f.m2, {f.g1}).ok());            // un Mémo n'a pas de cible
        QVERIFY(!edit::targets(p, f.s3, {CueId::generate()}).ok());
    }

    // Mesure (risque signalé à l'étape 6) : coût de la copie immuable du projet transmise au
    // moteur après chaque modification, sur 5 000 cues. Seuil large : il détecte une régression
    // grossière, pas une performance fine (les chiffres sont affichés et reportés dans TESTING.md).
    void snapshotCostWith5000Cues()
    {
        auto types = createBuiltinCueTypeRegistry();
        CommandDispatcher d(makeLargeProject(types));
        QCOMPARE(d.project().cueCount(), size_t(5000));
        const CueId target = d.project().cueLists().front().children.front();
        std::vector<qint64> us;
        for (int i = 0; i < 30; ++i) {
            QVERIFY(d.execute(must(edit::name(d.project(), target, QStringLiteral("Nom %1").arg(i)))).ok());
            QElapsedTimer t;
            t.start();
            const auto snap = d.snapshot();
            us.push_back(t.nsecsElapsed() / 1000);
            QCOMPARE(snap->cueCount(), size_t(5000));
        }
        std::sort(us.begin(), us.end());
        qInfo("Copie du projet (5 000 cues) : médiane %lld µs, max %lld µs sur 30 essais",
              static_cast<long long>(us[us.size() / 2]), static_cast<long long>(us.back()));
        QVERIFY2(us[us.size() / 2] < 200000, "copie de plus de 200 ms");
    }
};

QTEST_GUILESS_MAIN(TstCommands)
#include "tst_commands.moc"
