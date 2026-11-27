#pragma once

#include "core/Result.h"
#include "media_api/IAudioEngine.h"
#include "model/Project.h"
#include "settings/Preferences.h"

#include <functional>
#include <optional>
#include <vector>

namespace cueba {

// Patch audio de la machine (phase 3, étape 6c) : relie les sorties logiques d'un projet à des
// périphériques réels. Le patch est dans les préférences de la machine, par projet ; il n'est
// jamais écrit dans le projet ni dans un paquet exporté.
//
// Règle de sûreté : une sortie qui n'est pas reliée, ou dont le périphérique n'a pas assez de
// canaux, n'est pas transmise au moteur audio. Ses cues échouent (« non reliée ») : jamais de son
// sur une autre sortie.

enum class OutputPatchState {
    Patched,           // reliée, périphérique présent
    DeviceAbsent,      // reliée, périphérique absent ou débranché (il sera rouvert à son retour)
    NotEnoughChannels, // reliée, mais le périphérique n'a pas les canaux demandés : non transmise
    Unpatched,         // non reliée sur cette machine
};

struct OutputPatchStatus {
    AudioOutputDefId output;
    QString outputName;
    int channels = 0;
    OutputPatchState state = OutputPatchState::Unpatched;
    std::optional<AudioPatchPoint> point; // vide : non reliée
    QString deviceName;                   // nom lisible si le périphérique est connu
    bool fromLegacy = false;              // reprise de l'ancien réglage (projet migré non enregistré)
    QString describe() const;             // en français, pour l'interface et le journal
};

struct PatchResolution {
    AudioPatch engine;                     // ce qui est transmis au moteur audio
    std::vector<OutputPatchStatus> outputs; // une par sortie du projet, dans l'ordre du projet
    QStringList unusableNames() const;     // non reliées, ou canaux insuffisants
};

// Proposition, jamais appliquée d'elle-même (un clic de l'opérateur, refusé en Mode Spectacle) :
//  - OtherProject : une sortie non reliée de ce projet porte le même nom (casse confondue) qu'une
//    sortie reliée d'un autre projet de cette machine ;
//  - SameCard (K31) : le périphérique d'une sortie est absent, mais un périphérique présent est sur
//    la même carte physique, avec assez de canaux (port ou profil changé : HDMI…) ;
//  - SameName (K31) : à défaut, un périphérique présent porte le même nom lisible, sur une autre
//    carte (ou une carte inconnue) : proposé avec un avertissement.
struct PatchProposal {
    enum class Reason { OtherProject, SameCard, SameName };
    AudioOutputDefId output;
    QString outputName;
    AudioPatchPoint point;
    QString fromProject;
    Reason reason = Reason::OtherProject;
    QString warning = {}; // vide : aucun
    QString label() const; // texte du bouton, en français
};

// État de chaque sortie et patch du moteur. legacyAllowed : le projet a été lu dans un format
// antérieur au 3 et n'a pas encore été enregistré au format 3 ; l'ancien réglage par nom
// (Preferences::legacyAudioOutputs) relie alors ses sorties qui n'ont pas de patch propre.
// devices : liste réelle du moteur (vide : moteur indisponible, tout est « absent »).
PatchResolution resolveAudioPatch(const Project& project, const Preferences& prefs, bool legacyAllowed,
                                  const std::vector<AudioDeviceInfo>& devices);

// devices : liste réelle du moteur (propositions « même carte » / « même nom » pour les sorties dont
// le périphérique est absent) ; vide : seulement les propositions venant des autres projets.
std::vector<PatchProposal> audioPatchProposals(const Project& project, const Preferences& prefs,
                                               const std::vector<AudioDeviceInfo>& devices = {});

// Après l'enregistrement d'un projet migré au format 3 : les sorties reliées par l'ancien réglage
// reçoivent ce réglage dans leur patch propre (rien ne change de sortie). L'ancien réglage reste.
Preferences withLegacyPatchCommitted(const Preferences& prefs, const Project& project);

// Retient le nom lisible et la carte physique des périphériques reliés présents (tous projets) :
// le nom est montré pendant une absence au lieu de l'identifiant PipeWire, la carte sert à
// proposer une reliaison (K31). Ce n'est pas une modification du patch : aucun verrou. Renvoie les
// préférences inchangées si rien n'a changé.
Preferences withDeviceInfoRemembered(const Preferences& prefs, const std::vector<AudioDeviceInfo>& devices);

// Nom montré dans les propositions, mis à jour (par exemple après le premier enregistrement). Ce
// n'est pas une modification du patch : aucun verrou.
Preferences withPatchLabel(const Preferences& prefs, const Project& project, const QString& projectLabel);

// Seule porte de modification du patch. locked() vrai (Mode Spectacle) : toute modification est
// refusée, quelle que soit son origine (fenêtre, raccourci, commande externe).
class AudioPatchManager {
public:
    explicit AudioPatchManager(std::function<bool()> locked) : m_locked(std::move(locked)) {}

    // Relie (point) ou délie (nullopt) une sortie du projet. Renvoie les préférences modifiées,
    // sans les écrire. Refusé : Mode Spectacle, sortie inconnue, premier canal invalide.
    // projectLabel : nom montré dans les propositions (nom du fichier) ; vide : nom du projet.
    Result<Preferences> withPoint(const Preferences& prefs, const Project& project, AudioOutputDefId output,
                                  std::optional<AudioPatchPoint> point, const QString& projectLabel = {}) const;
    // Applique des propositions (validées par l'opérateur), en une fois.
    Result<Preferences> withProposals(const Preferences& prefs, const Project& project,
                                      const std::vector<PatchProposal>& accepted, const QString& projectLabel = {}) const;

private:
    std::function<bool()> m_locked;
};

} // namespace cueba
