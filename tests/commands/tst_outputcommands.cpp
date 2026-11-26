#include "commands/CommandDispatcher.h"
#include "commands/ListCommands.h"
#include "commands/OutputCommands.h"
#include "project/ProjectFormat.h"
#include "support/ModelHelpers.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace cueba;
using namespace cueba::test;

// Étape 6c : sorties audio logiques du projet, sortie et matrice d'une cue Audio, collage entre
// projets. Tout passe par les commandes : annulable, refusé en Mode Spectacle.

namespace {

template <typename T>
T must(Result<T> r)
{
    if (!r.ok())
        qFatal("fabrique de commande : %s", qPrintable(r.error().message));
    return std::move(r).value();
}

struct Show {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    CueListId list = CueListId::generate();
    AudioOutputDef facade{AudioOutputDefId::generate(), QStringLiteral("Façade"), 2};
    AudioOutputDef retours{AudioOutputDefId::generate(), QStringLiteral("Retours"), 4};
    CueId a1, a2, memo;

    // 1 Audio → Façade · 2 Audio → Retours (canal 1 → 4) · 3 Mémo
    Project build()
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("Le Songe"), types);
        if (!b.addCueList(list, QStringLiteral("L")).ok() || !b.addAudioOutput(facade).ok() || !b.addAudioOutput(retours).ok())
            qFatal("projet");
        Cue c1 = makeCue(*types, cuetype::Audio, "1", "Pluie");
        c1.paramsAs<AudioParams>()->output = facade.id;
        a1 = addCue(b, std::move(c1), ContainerRef::list(list));
        Cue c2 = makeCue(*types, cuetype::Audio, "2", "Vent");
        c2.paramsAs<AudioParams>()->output = retours.id;
        c2.paramsAs<AudioParams>()->routing = {{1, 4, -3.0}};
        a2 = addCue(b, std::move(c2), ContainerRef::list(list));
        memo = addCue(b, makeCue(*types, cuetype::Memo, "3"), ContainerRef::list(list));
        return std::move(b).build();
    }
};

const AudioParams& audioOf(const Project& p, CueId id) { return *p.findCue(id)->paramsAs<AudioParams>(); }

} // namespace

class TstOutputCommands : public QObject {
    Q_OBJECT

    void roundTrip(CommandDispatcher& d, std::unique_ptr<ICommand> cmd)
    {
        const Project before = d.project();
        auto r = d.execute(std::move(cmd));
        QVERIFY2(r.ok(), r.ok() ? "" : qPrintable(r.error().message));
        const Project after = d.project();
        QVERIFY(!(before == after));
        QVERIFY(d.undo().ok());
        QVERIFY(d.project() == before);
        QVERIFY(d.redo().ok());
        QVERIFY(d.project() == after);
        QVERIFY(d.undo().ok());
    }

private slots:
    void newProjectHasPrincipaleAndNewCuesUseIt()
    {
        Show s;
        const Project p = ProjectBuilder::createEmpty(QStringLiteral("Neuf"), s.types);
        QCOMPARE(p.audioOutputs().size(), size_t(1));
        QCOMPARE(p.audioOutputs()[0].name, QStringLiteral("Principale"));
        QCOMPARE(p.audioOutputs()[0].channels, 2);
        auto cue = s.types->createCue(cuetype::Audio, p);
        QVERIFY(cue.ok());
        QCOMPARE(cue.value().paramsAs<AudioParams>()->output, p.audioOutputs()[0].id);
        QVERIFY(cue.value().paramsAs<AudioParams>()->routing.empty());
        // Sans sortie dans le projet : aucune (signalée par la validation), jamais inventée.
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("Vide"), s.types);
        const Project empty = std::move(b).build();
        QVERIFY(s.types->createCue(cuetype::Audio, empty).value().paramsAs<AudioParams>()->output.isNull());
    }

    void everyOutputCommandRoundTrips()
    {
        Show s;
        CommandDispatcher d(s.build());
        roundTrip(d, must(edit::addAudioOutput(d.project(), QStringLiteral("Multi 8"), 8)));
        roundTrip(d, must(edit::renameAudioOutput(d.project(), s.facade.id, QStringLiteral("Face"))));
        roundTrip(d, must(edit::audioOutputChannels(d.project(), s.facade.id, 6)));
        roundTrip(d, must(edit::removeAudioOutput(d.project(), s.facade.id, s.retours.id)));
    }

    void renameKeepsCuesAndIdentity()
    {
        Show s;
        CommandDispatcher d(s.build());
        QVERIFY(d.execute(must(edit::renameAudioOutput(d.project(), s.facade.id, QStringLiteral("Face jardin")))).ok());
        QCOMPARE(d.project().findAudioOutput(s.facade.id)->name, QStringLiteral("Face jardin"));
        QCOMPARE(audioOf(d.project(), s.a1).output, s.facade.id); // la cue suit, par identifiant
        // Noms : unique (casse confondue), non vide.
        QCOMPARE(edit::renameAudioOutput(d.project(), s.facade.id, QStringLiteral("RETOURS")).error().code, ErrorCode::AlreadyExists);
        QVERIFY(!edit::renameAudioOutput(d.project(), s.facade.id, QStringLiteral("   ")).ok());
        QCOMPARE(edit::addAudioOutput(d.project(), QStringLiteral("retours"), 2).error().code, ErrorCode::AlreadyExists);
        QVERIFY(!edit::addAudioOutput(d.project(), QStringLiteral("Trop"), kMaxAudioChannels + 1).ok());
        QVERIFY(!edit::addAudioOutput(d.project(), QStringLiteral("Rien"), 0).ok());
    }

    void reducingChannelsRefusedWhenARouteWouldVanish()
    {
        Show s;
        CommandDispatcher d(s.build());
        const Project before = d.project();
        auto r = d.execute(must(edit::audioOutputChannels(d.project(), s.retours.id, 2))); // la cue 2 route vers le canal 4
        QVERIFY(!r.ok());
        QVERIFY2(r.error().message.contains(QStringLiteral("2 Vent")), qPrintable(r.error().message));
        QVERIFY(d.project() == before);
        QVERIFY(d.execute(must(edit::audioOutputChannels(d.project(), s.retours.id, 8))).ok()); // agrandir : toujours possible
    }

    void removingAnOutputNeverLeavesACueWithout()
    {
        Show s;
        CommandDispatcher d(s.build());
        const Project before = d.project();
        // Utilisée et sans remplacement : refusé, avec le nombre de cues.
        auto r = d.execute(must(edit::removeAudioOutput(d.project(), s.facade.id)));
        QVERIFY(!r.ok());
        QVERIFY2(r.error().message.contains(QStringLiteral("1 cue")), qPrintable(r.error().message));
        // Remplacement trop étroit pour la matrice de la cue 2 (canal 4 → sortie de 2 canaux) : refusé.
        r = d.execute(must(edit::removeAudioOutput(d.project(), s.retours.id, s.facade.id)));
        QVERIFY(!r.ok());
        QVERIFY2(r.error().message.contains(QStringLiteral("2 Vent")), qPrintable(r.error().message));
        QVERIFY(d.project() == before);
        // Remplacement valable : une seule étape d'annulation.
        QVERIFY(d.execute(must(edit::removeAudioOutput(d.project(), s.facade.id, s.retours.id))).ok());
        QVERIFY(!d.project().findAudioOutput(s.facade.id));
        QCOMPARE(audioOf(d.project(), s.a1).output, s.retours.id);
        QVERIFY(d.undo().ok());
        QVERIFY(d.project() == before);
        QCOMPARE(d.project().audioOutputs().front().id, s.facade.id); // même place
        // Sortie inutilisée : supprimée sans remplacement.
        QVERIFY(d.execute(must(edit::addAudioOutput(d.project(), QStringLiteral("Libre"), 2))).ok());
        const AudioOutputDefId libre = d.project().findAudioOutputByName(QStringLiteral("Libre"))->id;
        QVERIFY(d.execute(must(edit::removeAudioOutput(d.project(), libre))).ok());
        QVERIFY(!d.project().findAudioOutput(libre));
    }

    void cueOutputAndRoutingAreChecked()
    {
        Show s;
        CommandDispatcher d(s.build());
        // Sortie : doit exister ; la matrice doit y tenir.
        QCOMPARE(edit::audioOutput(d.project(), s.a1, AudioOutputDefId::generate()).error().code, ErrorCode::NotFound);
        auto narrow = edit::audioOutput(d.project(), s.a2, s.facade.id); // 1 → 4 dans 2 canaux
        QVERIFY(!narrow.ok());
        QVERIFY2(narrow.error().message.contains(QStringLiteral("Façade")), qPrintable(narrow.error().message));
        QVERIFY(!edit::audioOutput(d.project(), s.memo, s.facade.id).ok()); // pas une cue Audio
        QVERIFY(d.execute(must(edit::audioOutput(d.project(), s.a1, s.retours.id))).ok());
        QCOMPARE(audioOf(d.project(), s.a1).output, s.retours.id);

        // Matrice : gains de −60 à +6 dB, canaux dans les limites, sans doublon. Message clair.
        const std::vector<AudioRoute> good{{1, 1, -60.0}, {2, 4, 6.0}, {1, 3, -12.5}};
        QVERIFY(d.execute(must(edit::audioRouting(d.project(), s.a1, good))).ok());
        QCOMPARE(audioOf(d.project(), s.a1).routing, good);
        const std::vector<std::pair<std::vector<AudioRoute>, QString>> bad{
            {{{1, 1, -60.5}}, QStringLiteral("gain de -60,5 dB hors de -60 … +6 dB")},
            {{{1, 1, 6.1}}, QStringLiteral("gain de 6,1 dB hors de -60 … +6 dB")},
            {{{1, 1, std::numeric_limits<double>::quiet_NaN()}}, QStringLiteral("dB")},
            {{{1, 5, 0.0}}, QStringLiteral("canal de sortie 5")},
            {{{0, 1, 0.0}}, QStringLiteral("canal source 0")},
            {{{kMaxAudioChannels + 1, 1, 0.0}}, QStringLiteral("canal source")},
            {{{1, 1, 0.0}, {1, 1, -3.0}}, QStringLiteral("deux fois")},
        };
        for (const auto& [routing, expected] : bad) {
            auto r = edit::audioRouting(d.project(), s.a1, routing);
            QVERIFY(!r.ok());
            QVERIFY2(r.error().message.contains(expected), qPrintable(r.error().message + QStringLiteral(" / attendu : ") + expected));
            QVERIFY(r.error().message.startsWith(QStringLiteral("Routage refusé")));
        }
        QVERIFY(d.execute(must(edit::audioRouting(d.project(), s.a1, {}))).ok()); // retour au direct
        QVERIFY(audioOf(d.project(), s.a1).routing.empty());
    }

    void showModeRefusesOutputsAndRouting()
    {
        // N10, dans la logique : rien de ce qui touche au routage ne passe en Mode Spectacle.
        Show s;
        CommandDispatcher d(s.build());
        d.setMode(AppMode::Show);
        const Project before = d.project();
        std::vector<std::unique_ptr<ICommand>> commands;
        commands.push_back(must(edit::addAudioOutput(before, QStringLiteral("X"), 2)));
        commands.push_back(must(edit::renameAudioOutput(before, s.facade.id, QStringLiteral("X"))));
        commands.push_back(must(edit::audioOutputChannels(before, s.facade.id, 4)));
        commands.push_back(must(edit::removeAudioOutput(before, s.facade.id, s.retours.id)));
        commands.push_back(must(edit::audioOutput(before, s.a1, s.retours.id)));
        commands.push_back(must(edit::audioRouting(before, s.a1, {{1, 2, 0.0}})));
        for (auto& cmd : commands) {
            auto r = d.execute(std::move(cmd));
            QVERIFY(!r.ok());
            QCOMPARE(r.error().code, ErrorCode::LockedInShowMode);
        }
        QVERIFY(d.project() == before);
    }

    void fragmentsCarryTheirOutputs()
    {
        Show s;
        const Project p = s.build();
        const CueFragment fragment = extractFragment(p, {s.a2, s.memo});
        QCOMPARE(fragment.audioOutputs, (std::vector<AudioOutputDef>{s.retours})); // seulement celles utilisées
        const QByteArray data = serializeCueFragment(fragment, *s.types, {});
        auto back = deserializeCueFragment(data, *s.types, {});
        QVERIFY2(back.ok(), back.ok() ? "" : qPrintable(back.error().message));
        QCOMPARE(back.value().audioOutputs, fragment.audioOutputs);
        QVERIFY(back.value().nodes[0].cue == fragment.nodes[0].cue);

        // Fragment au format 2 (version précédente dans le presse-papiers) : le nom devient une sortie.
        QJsonObject root = QJsonDocument::fromJson(data).object();
        root.insert(QStringLiteral("formatVersion"), 2);
        root.remove(QStringLiteral("audioOutputs"));
        QJsonArray cues = root.value(u"cues").toArray();
        QJsonObject cue = cues[0].toObject();
        QJsonObject params = cue.value(u"params").toObject();
        params.insert(QStringLiteral("output"), QStringLiteral("Retours"));
        params.remove(QStringLiteral("routing"));
        cue.insert(QStringLiteral("params"), params);
        cues[0] = cue;
        root.insert(QStringLiteral("cues"), cues);
        auto v2 = deserializeCueFragment(QJsonDocument(root).toJson(), *s.types, {});
        QVERIFY2(v2.ok(), v2.ok() ? "" : qPrintable(v2.error().message));
        QCOMPARE(v2.value().audioOutputs.size(), size_t(1));
        QCOMPARE(v2.value().audioOutputs[0].name, QStringLiteral("Retours"));
        QCOMPARE(v2.value().nodes[0].cue.paramsAs<AudioParams>()->output, v2.value().audioOutputs[0].id);
    }

    void pasteReconcilesOutputsInOneUndoStep()
    {
        Show s;
        const Project source = s.build();
        const CueFragment fragment = extractFragment(source, {s.a1, s.a2});

        // Dans le même projet : mêmes identifiants, rien d'ajouté.
        {
            CommandDispatcher d(s.build());
            ListEdit e = must(edit::paste(d.project(), fragment, ContainerRef::list(s.list), -1));
            QVERIFY(d.execute(std::move(e.command)).ok());
            QCOMPARE(d.project().audioOutputs().size(), size_t(2));
            QCOMPARE(audioOf(d.project(), e.select[0]).output, s.facade.id);
        }
        // Dans un autre projet : « façade » (même nom, autre identifiant) est reprise ; « Retours »
        // est ajoutée ; une seule annulation retire les cues et la sortie ajoutée.
        CommandDispatcher d(ProjectBuilder::createEmpty(QStringLiteral("Autre"), s.types));
        QVERIFY(d.execute(must(edit::renameAudioOutput(d.project(), d.project().audioOutputs()[0].id, QStringLiteral("façade")))).ok());
        const AudioOutputDefId local = d.project().audioOutputs()[0].id;
        const Project before = d.project();
        ListEdit e = must(edit::paste(d.project(), fragment, ContainerRef::list(d.project().cueLists().front().id), -1));
        QVERIFY(d.execute(std::move(e.command)).ok());
        QCOMPARE(d.project().audioOutputs().size(), size_t(2));
        QCOMPARE(audioOf(d.project(), e.select[0]).output, local);
        QVERIFY(d.project().findAudioOutput(s.retours.id));
        QCOMPARE(d.project().findAudioOutput(s.retours.id)->channels, 4);
        QCOMPARE(audioOf(d.project(), e.select[1]).output, s.retours.id);
        QCOMPARE(audioOf(d.project(), e.select[1]).routing, (std::vector<AudioRoute>{{1, 4, -3.0}}));
        QVERIFY(d.undo().ok());
        QVERIFY(d.project() == before);
        QVERIFY(d.redo().ok());
        QVERIFY(d.project().findAudioOutput(s.retours.id));
    }

    void serializedProjectHoldsNoMachineSetting()
    {
        // Le projet ne connaît que ses sorties logiques : aucun champ de périphérique ni de canal
        // physique ne peut y être écrit (le patch est dans les préférences de la machine).
        Show s;
        const QJsonObject root = QJsonDocument::fromJson(serializeProject(s.build(), {})).object();
        for (const QJsonValue& v : root.value(u"audioOutputs").toArray())
            QCOMPARE(v.toObject().keys(), (QStringList{QStringLiteral("channels"), QStringLiteral("id"), QStringLiteral("name")}));
    }
};

QTEST_GUILESS_MAIN(TstOutputCommands)
#include "tst_outputcommands.moc"
