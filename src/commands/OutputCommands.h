#pragma once

#include "commands/Command.h"
#include "model/BuiltinCueTypes.h"
#include "model/ModelMutator.h"

#include <memory>
#include <optional>
#include <vector>

namespace cueba {

// Sorties audio logiques du projet (phase 3, étape 6c). Ce sont des modifications du projet :
// elles passent par le CommandDispatcher (annulables, refusées en Mode Spectacle).

class AddAudioOutputCommand final : public ICommand {
public:
    explicit AddAudioOutputCommand(AudioOutputDef output, int index = -1);
    QString text() const override { return QStringLiteral("Ajouter la sortie audio « %1 »").arg(m_output.name); }
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    AudioOutputDef m_output;
    int m_index;
};

// Nom et nombre de canaux (même identifiant). Réduire les canaux est refusé si une cue route
// vers un canal qui disparaîtrait (la liste des cues est donnée).
class EditAudioOutputCommand final : public ICommand {
public:
    EditAudioOutputCommand(AudioOutputDef before, AudioOutputDef after, QString text);
    QString text() const override { return m_text; }
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    AudioOutputDef m_before;
    AudioOutputDef m_after;
    QString m_text;
};

// Suppression. Une sortie visée par des cues ne se supprime qu'avec une sortie de remplacement,
// vers laquelle ces cues sont dirigées dans la même étape d'annulation. Jamais de cue sans sortie.
class RemoveAudioOutputCommand final : public ICommand {
public:
    RemoveAudioOutputCommand(AudioOutputDefId id, std::optional<AudioOutputDefId> replacement);
    QString text() const override { return m_text; }
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    AudioOutputDefId m_id;
    std::optional<AudioOutputDefId> m_replacement;
    QString m_text = QStringLiteral("Supprimer la sortie audio");
    std::optional<AudioOutputDef> m_removed;
    int m_index = -1;
    std::vector<std::pair<Cue, Cue>> m_retargeted; // (avant, après)
};

// Cues qui visent une sortie (selon leur type), dans l'ordre d'affichage.
std::vector<CueId> cuesUsingAudioOutput(const Project& p, AudioOutputDefId id);

namespace edit {
using CommandResult = Result<std::unique_ptr<ICommand>>;

// Nouvelle sortie (identifiant généré) ; nom unique, 1 à kMaxAudioChannels canaux.
CommandResult addAudioOutput(const Project& p, const QString& name, int channels);
CommandResult renameAudioOutput(const Project& p, AudioOutputDefId id, const QString& name);
CommandResult audioOutputChannels(const Project& p, AudioOutputDefId id, int channels);
CommandResult removeAudioOutput(const Project& p, AudioOutputDefId id, std::optional<AudioOutputDefId> replacement = std::nullopt);
// Sortie d'une cue Audio. Refusé si la sortie n'existe pas, ou si la matrice de la cue ne tient
// pas dans ses canaux (message clair, rien n'est modifié).
CommandResult audioOutput(const Project& p, CueId id, AudioOutputDefId output);
// Matrice d'une cue Audio : canaux dans les limites, gains de −60 à +6 dB, sans doublon.
// Vide : direct.
CommandResult audioRouting(const Project& p, CueId id, std::vector<AudioRoute> routing);
} // namespace edit

} // namespace cueba
