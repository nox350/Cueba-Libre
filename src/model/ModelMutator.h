#pragma once

#include "core/Result.h"
#include "model/Project.h"

#include <vector>

namespace cueba {

class CommandDispatcher;

// Sous-arbre retiré du projet, suffisant pour le restaurer à l'identique.
struct RemovedSubtree {
    Location location;
    std::vector<Cue> cues; // préordre, racine en premier, enfants inclus
};

// Seul moyen de modifier un Project. Le constructeur est privé : seuls CommandDispatcher
// (commandes, annuler/rétablir, verrou de mode) et ProjectBuilder (construction d'un projet
// neuf) peuvent en obtenir un. Chaque opération vérifie les invariants du modèle et ne
// modifie rien en cas d'erreur.
class ModelMutator {
public:
    const Project& project() const { return m_project; }

    // Insère une cue sans enfants. index = -1 : à la fin.
    Result<void> insertCue(Cue cue, const ContainerRef& parent, int index = -1);
    Result<RemovedSubtree> removeSubtree(CueId id);
    Result<void> restoreSubtree(const RemovedSubtree& subtree);
    // index : position dans le nouveau parent, après retrait de l'ancienne position.
    Result<void> moveCue(CueId id, const ContainerRef& parent, int index);
    // Remplace les propriétés d'une cue existante (même identifiant, même type). Les enfants
    // sont conservés : ils ne se modifient que par insertion, suppression ou déplacement.
    Result<void> replaceCue(const Cue& updated);

    void setProjectName(const QString& name);

    // Sorties audio logiques. Nom non vide et unique (majuscules et minuscules confondues),
    // 1 à kMaxAudioChannels canaux, identifiant non nul et unique. index = -1 : à la fin.
    Result<void> insertAudioOutput(const AudioOutputDef& output, int index = -1);
    Result<void> replaceAudioOutput(const AudioOutputDef& output); // même identifiant
    // Retire la sortie et renvoie sa position. Les cues qui la visent ne sont pas modifiées ici.
    Result<int> removeAudioOutput(AudioOutputDefId id);
    Result<void> addCueList(CueListId id, const QString& name);
    Result<void> renameCueList(CueListId id, const QString& name);

private:
    friend class CommandDispatcher;
    friend class ProjectBuilder;
    explicit ModelMutator(Project& project) : m_project(project) {}

    std::vector<CueId>* mutableChildren(const ContainerRef& c);
    Result<void> checkNumberFree(const CueNumber& number, CueId self) const;
    Result<void> checkInsertTarget(const ContainerRef& parent, int index, int& resolved) const;

    Project& m_project;
};

// Construit un projet neuf (création, lecture d'un fichier). Ne peut pas modifier un projet existant.
class ProjectBuilder {
public:
    ProjectBuilder(ProjectId id, QString name, std::shared_ptr<const CueTypeRegistry> types);

    Result<void> addCueList(CueListId id, const QString& name);
    // Ajoute une cue à la fin du conteneur. Le parent doit avoir été ajouté avant.
    Result<void> addCue(Cue cue, const ContainerRef& parent);
    Result<void> addAudioOutput(const AudioOutputDef& output);
    const Project& project() const { return m_project; }
    Project build() && { return std::move(m_project); }

    // Projet vide avec une liste « Liste principale » et une sortie audio « Principale » (2 canaux).
    static Project createEmpty(const QString& name, std::shared_ptr<const CueTypeRegistry> types);

private:
    Project m_project;
};

} // namespace cueba
