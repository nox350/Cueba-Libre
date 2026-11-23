#pragma once

#include "commands/Command.h"
#include "model/BuiltinCueTypes.h"
#include "model/ModelMutator.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace cueba {

class CreateCueCommand final : public ICommand {
public:
    // index = -1 : à la fin du conteneur.
    CreateCueCommand(Cue cue, ContainerRef parent, int index = -1);
    QString text() const override;
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    Cue m_cue;
    ContainerRef m_parent;
    int m_index;
};

// Que faire des cibles qui désignent des cues supprimées.
enum class ReferencePolicy {
    Keep,  // conservées (références cassées, signalées par la validation)
    Clear, // retirées des cues qui les ciblaient
};

class DeleteCuesCommand final : public ICommand {
public:
    DeleteCuesCommand(std::vector<CueId> ids, ReferencePolicy policy = ReferencePolicy::Keep);
    QString text() const override;
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    std::vector<CueId> m_ids;
    ReferencePolicy m_policy;
    std::vector<RemovedSubtree> m_removed;               // dans l'ordre des suppressions
    std::vector<std::pair<Cue, Cue>> m_cleanedTargets;  // (avant, après)
};

class MoveCueCommand final : public ICommand {
public:
    // index : position dans le nouveau parent, après retrait de l'ancienne position (-1 = fin).
    MoveCueCommand(CueId id, ContainerRef parent, int index);
    QString text() const override;
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    CueId m_id;
    ContainerRef m_parent;
    int m_index;
    std::optional<Location> m_from;
};

// Modification des propriétés d'une cue (état complet avant / après).
class EditCueCommand final : public ICommand {
public:
    // mergeKey non vide : deux modifications successives de la même cue avec la même clé
    // fusionnent en une seule étape d'annulation (saisie continue).
    EditCueCommand(Cue before, Cue after, QString text, QString mergeKey = {});
    QString text() const override { return m_text; }
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;
    bool mergeWith(const ICommand& next) override;

private:
    Cue m_before;
    Cue m_after;
    QString m_text;
    QString m_mergeKey;
};

class RenameProjectCommand final : public ICommand {
public:
    RenameProjectCommand(QString before, QString after);
    QString text() const override { return QStringLiteral("Renommer le projet"); }
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    QString m_before;
    QString m_after;
};

// Fabriques de commandes d'édition : elles lisent l'état courant et vérifient les entrées.
namespace edit {
using CommandResult = Result<std::unique_ptr<ICommand>>;

CommandResult cue(const Project& p, CueId id, const QString& text, const std::function<Result<void>(Cue&)>& modify,
                  const QString& mergeKey = {});
CommandResult number(const Project& p, CueId id, const QString& number);
CommandResult name(const Project& p, CueId id, const QString& name);
CommandResult notes(const Project& p, CueId id, const QString& notes);
CommandResult description(const Project& p, CueId id, const QString& description);
CommandResult color(const Project& p, CueId id, CueColor color);
CommandResult enabled(const Project& p, CueId id, bool enabled);
CommandResult preWait(const Project& p, CueId id, Duration d);
CommandResult postWait(const Project& p, CueId id, Duration d);
CommandResult continueMode(const Project& p, CueId id, ContinueMode mode);
CommandResult targets(const Project& p, CueId id, std::vector<CueId> targets);
CommandResult waitDuration(const Project& p, CueId id, Duration d);
CommandResult groupMode(const Project& p, CueId id, GroupMode mode);
CommandResult groupLoop(const Project& p, CueId id, LoopConfig loop);
// Paramètres d'une cue Audio (une étape d'annulation, intitulée « text ») ; refusé pour un autre type.
CommandResult audio(const Project& p, CueId id, const QString& text, const std::function<void(AudioParams&)>& modify);
// Choix du fichier d'une cue Audio, en une étape d'annulation. Le nom suit le fichier (nom du
// fichier sans sa dernière extension) tant qu'il n'a pas été modifié à la main : nom vide, ou égal
// au nom tiré de l'ancien fichier. Aucun accès au disque.
CommandResult audioFile(const Project& p, CueId id, const QString& path);
QString nameFromMediaFile(const QString& path);
// Zone lue dans le fichier (réglage d'édition, enregistré) : Début, et Fin (vide : fin réelle du
// fichier). Une zone inversée ou vide est refusée avec un message, rien n'est modifié. Une Fin
// au-delà du fichier est acceptée : la lecture s'arrête à la fin réelle (aucun accès au disque ici).
CommandResult audioRegionStart(const Project& p, CueId id, Duration start);
CommandResult audioRegionEnd(const Project& p, CueId id, std::optional<Duration> end);
} // namespace edit

} // namespace cueba
