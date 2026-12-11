#include "hardware/AudioPatch.h"
#include "model/BuiltinCueTypes.h"
#include "model/ModelMutator.h"

#include <QtTest>

using namespace cueba;

// Étape 6c.2 : patch audio de la machine, par projet. Jamais de son sur une autre sortie : une
// sortie non reliée, ou sans les canaux demandés, n'est pas transmise au moteur.

namespace {

AudioDeviceInfo device(const char* id, const char* name, int channels, bool connected = true)
{
    AudioDeviceInfo d;
    d.persistentId = QString::fromLatin1(id);
    d.name = QString::fromUtf8(name);
    d.backend = QStringLiteral("pipewire");
    d.maxOutputChannels = channels;
    d.connected = connected;
    return d;
}

struct Rig {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    AudioOutputDef principale{AudioOutputDefId::generate(), QStringLiteral("Principale"), 2};
    AudioOutputDef retours{AudioOutputDefId::generate(), QStringLiteral("Retours"), 2};
    AudioOutputDef multi{AudioOutputDefId::generate(), QStringLiteral("Multi 8"), 8};
    std::vector<AudioDeviceInfo> devices{device("razer", "Razer BlackShark", 2), device("carte", "Carte mère", 8),
                                         device("hdmi", "HDMI NVIDIA", 2, false)};

    Project project(QString name = QStringLiteral("Le Songe"))
    {
        ProjectBuilder b(ProjectId::generate(), std::move(name), types);
        if (!b.addCueList(CueListId::generate(), QStringLiteral("L")).ok())
            qFatal("liste");
        for (const AudioOutputDef& o : {principale, retours, multi})
            if (!b.addAudioOutput(o).ok())
                qFatal("sortie");
        return std::move(b).build();
    }
};

const OutputPatchStatus& statusOf(const PatchResolution& r, AudioOutputDefId id)
{
    for (const OutputPatchStatus& s : r.outputs)
        if (s.output == id)
            return s;
    qFatal("sortie absente de la résolution");
    Q_UNREACHABLE(); // MSVC ne sait pas que qFatal ne revient pas (C4715)
}

} // namespace

class TstAudioPatch : public QObject {
    Q_OBJECT
private slots:
    void statesAndEnginePatch()
    {
        Rig r;
        const Project p = r.project();
        AudioPatchManager manager([] { return false; });
        Preferences prefs;
        prefs = manager.withPoint(prefs, p, r.principale.id, AudioPatchPoint{QStringLiteral("razer"), 1, {}}).value();
        prefs = manager.withPoint(prefs, p, r.retours.id, AudioPatchPoint{QStringLiteral("carte"), 3, {}}).value();
        prefs = manager.withPoint(prefs, p, r.multi.id, AudioPatchPoint{QStringLiteral("carte"), 2, {}}).value(); // 2 … 9 > 8

        const PatchResolution res = resolveAudioPatch(p, prefs, false, r.devices);
        QCOMPARE(res.outputs.size(), size_t(3));
        QCOMPARE(statusOf(res, r.principale.id).state, OutputPatchState::Patched);
        QCOMPARE(statusOf(res, r.principale.id).deviceName, QStringLiteral("Razer BlackShark"));
        QCOMPARE(statusOf(res, r.retours.id).state, OutputPatchState::Patched);
        QCOMPARE(statusOf(res, r.multi.id).state, OutputPatchState::NotEnoughChannels);
        QVERIFY2(statusOf(res, r.multi.id).describe().contains(QStringLiteral("canaux 2 à 9")), qPrintable(statusOf(res, r.multi.id).describe()));
        QCOMPARE(res.unusableNames(), QStringList{QStringLiteral("Multi 8")});
        // Moteur : premiers canaux à partir de 0 ; la sortie sans les canaux demandés n'est pas transmise.
        QCOMPARE(res.engine.size(), size_t(2));
        QCOMPARE(res.engine[0].output.value, r.principale.id.toString());
        QCOMPARE(res.engine[0].devicePersistentId, QStringLiteral("razer"));
        QCOMPARE(res.engine[0].firstChannel, 0);
        QCOMPARE(res.engine[0].channelCount, 2);
        QCOMPARE(res.engine[1].firstChannel, 2);
        QCOMPARE(res.engine[1].devicePersistentId, QStringLiteral("carte"));

        // Périphérique débranché ou inconnu : « absent », mais transmis (le moteur le rouvrira).
        prefs = manager.withPoint(prefs, p, r.multi.id, AudioPatchPoint{QStringLiteral("hdmi"), 1, {}}).value();
        const PatchResolution absent = resolveAudioPatch(p, prefs, false, r.devices);
        QCOMPARE(statusOf(absent, r.multi.id).state, OutputPatchState::DeviceAbsent);
        QVERIFY(statusOf(absent, r.multi.id).describe().contains(QStringLiteral("absent")));
        QCOMPARE(absent.engine.size(), size_t(3));
        QVERIFY(absent.unusableNames().isEmpty());
        const PatchResolution noEngine = resolveAudioPatch(p, prefs, false, {}); // moteur indisponible
        for (const OutputPatchStatus& s : noEngine.outputs)
            QCOMPARE(s.state, OutputPatchState::DeviceAbsent);
    }

    void anotherMachineOrProjectIsNotPatched()
    {
        // Patch par projet : un autre projet (autre identifiant) n'est pas relié, même avec des
        // sorties de même nom ; il reçoit une proposition, jamais appliquée d'elle-même.
        Rig r;
        const Project songe = r.project();
        AudioPatchManager manager([] { return false; });
        Preferences prefs = manager.withPoint({}, songe, r.retours.id, AudioPatchPoint{QStringLiteral("carte"), 3, {}}).value();
        Rig other;
        const Project autre = other.project(QStringLiteral("Autre"));
        const PatchResolution res = resolveAudioPatch(autre, prefs, false, r.devices);
        QVERIFY(res.engine.empty());
        QCOMPARE(res.unusableNames().size(), 3);
        for (const OutputPatchStatus& s : res.outputs)
            QCOMPARE(s.state, OutputPatchState::Unpatched);

        const std::vector<PatchProposal> proposals = audioPatchProposals(autre, prefs);
        QCOMPARE(proposals.size(), size_t(1));
        QCOMPARE(proposals[0].output, other.retours.id);
        QCOMPARE(proposals[0].fromProject, QStringLiteral("Le Songe"));
        QCOMPARE(proposals[0].point.device, QStringLiteral("carte"));
        QCOMPARE(proposals[0].point.firstChannel, 3);
        // Validée par l'opérateur : la sortie est reliée.
        prefs = manager.withProposals(prefs, autre, proposals).value();
        QCOMPARE(statusOf(resolveAudioPatch(autre, prefs, false, r.devices), other.retours.id).state, OutputPatchState::Patched);
        QVERIFY(audioPatchProposals(autre, prefs).empty()); // déjà reliée : plus de proposition
    }

    void legacySettingUntilSavedInFormat3()
    {
        // Ancien réglage « Principale » → périphérique (préférences au format 1) : il relie un projet
        // migré tant qu'il n'est pas enregistré au format 3 ; à l'enregistrement, il devient le patch
        // du projet. Il reste dans les préférences pour les autres projets migrés.
        Rig r;
        const Project p = r.project();
        Preferences prefs;
        prefs.legacyAudioOutputs = {{QStringLiteral("Principale"), QStringLiteral("razer")}};

        const PatchResolution migrated = resolveAudioPatch(p, prefs, true, r.devices);
        QCOMPARE(statusOf(migrated, r.principale.id).state, OutputPatchState::Patched);
        QVERIFY(statusOf(migrated, r.principale.id).fromLegacy);
        QCOMPARE(statusOf(migrated, r.retours.id).state, OutputPatchState::Unpatched);
        QCOMPARE(resolveAudioPatch(p, prefs, false, r.devices).outputs[0].state, OutputPatchState::Unpatched); // projet neuf ou au format 3

        const Preferences committed = withLegacyPatchCommitted(prefs, p);
        QCOMPARE(committed.legacyAudioOutputs, prefs.legacyAudioOutputs); // gardé
        const auto& own = committed.audioPatch.at(p.id().toString());
        QCOMPARE(own.projectName, QStringLiteral("Le Songe"));
        QCOMPARE(own.outputs.size(), size_t(1));
        QCOMPARE(own.outputs.at(r.principale.id.toString()).device, QStringLiteral("razer"));
        const PatchResolution saved = resolveAudioPatch(p, committed, false, r.devices);
        QCOMPARE(statusOf(saved, r.principale.id).state, OutputPatchState::Patched);
        QVERIFY(!statusOf(saved, r.principale.id).fromLegacy);
        QCOMPARE(saved.engine, migrated.engine); // rien ne change de sortie

        // Un patch propre déjà présent n'est jamais remplacé par l'ancien réglage.
        AudioPatchManager manager([] { return false; });
        Preferences own2 = manager.withPoint(prefs, p, r.principale.id, AudioPatchPoint{QStringLiteral("carte"), 1, {}}).value();
        QCOMPARE(withLegacyPatchCommitted(own2, p).audioPatch.at(p.id().toString()).outputs.at(r.principale.id.toString()).device,
                 QStringLiteral("carte"));
        QCOMPARE(resolveAudioPatch(p, own2, true, r.devices).engine[0].devicePersistentId, QStringLiteral("carte"));
        // Aucun ancien réglage : rien n'est ajouté.
        QVERIFY(withLegacyPatchCommitted(Preferences{}, p).audioPatch.empty());
    }

    void absentDeviceKeepsItsReadableName()
    {
        // K31 : pendant une absence, l'état cite le dernier nom lisible connu, pas l'identifiant PipeWire.
        Rig r;
        const Project p = r.project();
        AudioPatchManager manager([] { return false; });
        Preferences prefs = manager.withPoint({}, p, r.principale.id, AudioPatchPoint{QStringLiteral("razer"), 1, {}}).value();
        prefs = manager.withPoint(prefs, p, r.retours.id, AudioPatchPoint{QStringLiteral("hdmi"), 1, {}}).value();
        QVERIFY(prefs.audioPatch.at(p.id().toString()).outputs.at(r.principale.id.toString()).deviceName.isEmpty());

        // Présents : noms retenus (le HDMI, débranché dans la liste, n'apprend rien).
        const Preferences named = withDeviceInfoRemembered(prefs, r.devices);
        const auto& outputs = named.audioPatch.at(p.id().toString()).outputs;
        QCOMPARE(outputs.at(r.principale.id.toString()).deviceName, QStringLiteral("Razer BlackShark"));
        QVERIFY(outputs.at(r.retours.id.toString()).deviceName.isEmpty());
        QCOMPARE(withDeviceInfoRemembered(named, r.devices), named); // rien de nouveau : inchangé

        // Razer débranché (disparu de la liste) : nom lisible, jamais l'identifiant.
        const std::vector<AudioDeviceInfo> unplugged{r.devices[1], r.devices[2]};
        const PatchResolution res = resolveAudioPatch(p, named, false, unplugged);
        const OutputPatchStatus& s = statusOf(res, r.principale.id);
        QCOMPARE(s.state, OutputPatchState::DeviceAbsent);
        QCOMPARE(s.deviceName, QStringLiteral("Razer BlackShark"));
        QVERIFY2(s.describe().contains(QStringLiteral("→ Razer BlackShark : périphérique absent")), qPrintable(s.describe()));
        QVERIFY(!s.describe().contains(QStringLiteral("razer :")));
        QCOMPARE(withDeviceInfoRemembered(named, unplugged), named); // une absence n'efface pas le nom
        // Aucun nom connu (patch écrit avant K31, périphérique absent) : l'identifiant, faute de mieux.
        QCOMPARE(statusOf(resolveAudioPatch(p, prefs, false, unplugged), r.principale.id).deviceName, QString());
        QVERIFY(statusOf(resolveAudioPatch(p, prefs, false, unplugged), r.principale.id).describe().contains(QStringLiteral("→ razer")));
        // Le périphérique change de nom lisible : le nouveau nom est retenu.
        std::vector<AudioDeviceInfo> renamed = r.devices;
        renamed[0].name = QStringLiteral("Razer (renommé)");
        QCOMPARE(withDeviceInfoRemembered(named, renamed).audioPatch.at(p.id().toString()).outputs.at(r.principale.id.toString()).deviceName,
                 QStringLiteral("Razer (renommé)"));
    }

    void sameCardProposalAfterAPortOrProfileChange()
    {
        // K31, cas réel du 27 novembre : la HDMI NVIDIA a changé de nœud (…hdmi-stereo-extra1 →
        // …hdmi-stereo) et de nom lisible (« HDMI 2 » → « HDMI »), sur la même carte. La sortie
        // passe « absente » ; une reliaison au nouveau nœud est proposée (même carte), jamais
        // appliquée d'elle-même, refusée en Mode Spectacle.
        Rig r;
        const Project p = r.project();
        const auto card = [](AudioDeviceInfo d, const char* c) {
            d.card = QString::fromLatin1(c);
            return d;
        };
        const AudioDeviceInfo before = card(device("alsa_output.pci-0000_01_00.1.hdmi-stereo-extra1", "Digital Stereo (HDMI 2)", 2), "alsa_card.pci-0000_01_00.1");
        const AudioDeviceInfo after = card(device("alsa_output.pci-0000_01_00.1.hdmi-stereo", "Stéréo numérique (HDMI)", 2), "alsa_card.pci-0000_01_00.1");
        bool show = false;
        AudioPatchManager manager([&] { return show; });
        Preferences prefs = manager.withPoint({}, p, r.retours.id, AudioPatchPoint{before.persistentId, 1, {}}).value();
        prefs = withDeviceInfoRemembered(prefs, {before});
        const AudioPatchPoint& kept = prefs.audioPatch.at(p.id().toString()).outputs.at(r.retours.id.toString());
        QCOMPARE(kept.card, QStringLiteral("alsa_card.pci-0000_01_00.1"));
        QCOMPARE(kept.deviceName, QStringLiteral("Digital Stereo (HDMI 2)"));
        // Présent : aucune proposition pour cette sortie.
        for (const PatchProposal& x : audioPatchProposals(p, prefs, {before}))
            QVERIFY(x.output != r.retours.id);

        // Port ou profil changé.
        const std::vector<AudioDeviceInfo> now{r.devices[0], after};
        QCOMPARE(statusOf(resolveAudioPatch(p, prefs, false, now), r.retours.id).state, OutputPatchState::DeviceAbsent);
        std::vector<PatchProposal> proposals = audioPatchProposals(p, prefs, now);
        const auto it = std::find_if(proposals.begin(), proposals.end(), [&](const PatchProposal& x) { return x.output == r.retours.id; });
        QVERIFY(it != proposals.end());
        QCOMPARE(it->reason, PatchProposal::Reason::SameCard);
        QCOMPARE(it->point.device, after.persistentId);
        QCOMPARE(it->point.firstChannel, 1);
        QCOMPARE(it->label(), QStringLiteral("Relier à « Stéréo numérique (HDMI) » (même carte)"));
        QVERIFY(it->warning.isEmpty());
        // Rien n'est appliqué sans clic : le patch reste l'ancien.
        QCOMPARE(prefs.audioPatch.at(p.id().toString()).outputs.at(r.retours.id.toString()).device, before.persistentId);
        // Mode Spectacle : refusé dans la logique.
        show = true;
        QCOMPARE(manager.withProposals(prefs, p, {*it}).error().code, ErrorCode::LockedInShowMode);
        show = false;
        const Preferences applied = manager.withProposals(prefs, p, {*it}).value();
        QCOMPARE(statusOf(resolveAudioPatch(p, applied, false, now), r.retours.id).state, OutputPatchState::Patched);
        QCOMPARE(applied.audioPatch.at(p.id().toString()).outputs.at(r.retours.id.toString()).card, after.card);

        // Pas assez de canaux sur la même carte : aucune proposition.
        AudioDeviceInfo mono = after;
        mono.maxOutputChannels = 1;
        for (const PatchProposal& x : audioPatchProposals(p, prefs, {r.devices[0], mono}))
            QVERIFY(x.output != r.retours.id);
        // Même nom lisible sur une autre carte : proposé, avec un avertissement.
        const AudioDeviceInfo lookalike = card(device("alsa_output.usb-autre", "Digital Stereo (HDMI 2)", 2), "alsa_card.usb-autre");
        proposals = audioPatchProposals(p, prefs, {r.devices[0], lookalike});
        const auto same = std::find_if(proposals.begin(), proposals.end(), [&](const PatchProposal& x) { return x.output == r.retours.id; });
        QVERIFY(same != proposals.end());
        QCOMPARE(same->reason, PatchProposal::Reason::SameName);
        QVERIFY(same->label().contains(QStringLiteral("autre carte : à vérifier")));
        QVERIFY(same->warning.contains(QStringLiteral("vérifiez que c'est le bon appareil")));
        // La même carte l'emporte sur le même nom.
        proposals = audioPatchProposals(p, prefs, {lookalike, after});
        QCOMPARE(std::find_if(proposals.begin(), proposals.end(), [&](const PatchProposal& x) { return x.output == r.retours.id; })->reason,
                 PatchProposal::Reason::SameCard);
        // Sans liste de périphériques : seulement les propositions des autres projets (comme avant).
        for (const PatchProposal& x : audioPatchProposals(p, prefs))
            QCOMPARE(x.reason, PatchProposal::Reason::OtherProject);
    }

    void managerRefusesInShowModeAndChecksItsInput()
    {
        Rig r;
        const Project p = r.project();
        bool show = false;
        AudioPatchManager manager([&] { return show; });
        Preferences prefs = manager.withPoint({}, p, r.principale.id, AudioPatchPoint{QStringLiteral("razer"), 1, {}}).value();
        QCOMPARE(prefs.audioPatch.at(p.id().toString()).outputs.at(r.principale.id.toString()).outputName, QStringLiteral("Principale"));

        show = true; // N10 : refusé dans la logique, quelle que soit l'origine
        for (auto result : {manager.withPoint(prefs, p, r.retours.id, AudioPatchPoint{QStringLiteral("razer"), 1, {}}),
                            manager.withPoint(prefs, p, r.principale.id, std::nullopt),
                            manager.withProposals(prefs, p, {{r.retours.id, QStringLiteral("Retours"), {QStringLiteral("razer"), 1, {}}, QStringLiteral("X")}})}) {
            QVERIFY(!result.ok());
            QCOMPARE(result.error().code, ErrorCode::LockedInShowMode);
            QVERIFY(result.error().message.contains(QStringLiteral("Mode Spectacle")));
        }
        show = false;
        QCOMPARE(manager.withPoint(prefs, p, AudioOutputDefId::generate(), AudioPatchPoint{QStringLiteral("razer"), 1, {}}).error().code,
                 ErrorCode::NotFound);
        QVERIFY(!manager.withPoint(prefs, p, r.retours.id, AudioPatchPoint{QString(), 1, {}}).ok());
        QVERIFY(!manager.withPoint(prefs, p, r.retours.id, AudioPatchPoint{QStringLiteral("razer"), 0, {}}).ok());
        // Délier : la sortie redevient non reliée ; le projet disparaît du patch s'il n'a plus rien.
        prefs = manager.withPoint(prefs, p, r.principale.id, std::nullopt).value();
        QVERIFY(prefs.audioPatch.empty());
    }
};

QTEST_GUILESS_MAIN(TstAudioPatch)
#include "tst_audiopatch.moc"
