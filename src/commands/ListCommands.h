#pragma once

#include "commands/CueCommands.h"
#include "model/Fragment.h"

#include <QStringList>

#include <functional>
#include <memory>
#include <optional>
#include <map>
#include <vector>

namespace cueba {

// Suite de commandes appliquée comme une seule étape d'annulation. Si l'une échoue, les
// précédentes sont annulées : aucune modification partielle.
class CompositeCommand final : public ICommand {
public:
    CompositeCommand(QString text, std::vector<std::unique_ptr<ICommand>> commands);
    QString text() const override { return m_text; }
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    QString m_text;
    std::vector<std::unique_ptr<ICommand>> m_commands;
};

// Déplace des cues, dans l'ordre donné, vers un conteneur : juste avant la cue « before » de ce
// conteneur, ou à la fin si elle est nulle. Les positions sont calculées à l'application.
class MoveCuesCommand final : public ICommand {
public:
    MoveCuesCommand(std::vector<CueId> ids, ContainerRef parent, CueId before = {});
    QString text() const override;
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    std::vector<CueId> m_ids;
    ContainerRef m_parent;
    CueId m_before;
    std::vector<Location> m_from; // position de départ de chaque cue, dans l'ordre des déplacements
};

// Insère les sous-arbres d'un fragment (identifiants déjà neufs) dans un conteneur.
// Sorties audio du fragment : une sortie de même identifiant dans le projet est gardée ; sinon,
// une sortie de même nom (majuscules et minuscules confondues) la remplace dans les cues
// collées ; sinon, elle est ajoutée au projet, dans la même étape d'annulation.
class InsertFragmentCommand final : public ICommand {
public:
    InsertFragmentCommand(QString text, CueFragment fragment, ContainerRef parent, int index);
    QString text() const override { return m_text; }
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    QString m_text;
    CueFragment m_fragment;
    ContainerRef m_parent;
    int m_index;
    std::vector<AudioOutputDefId> m_addedOutputs;
};

// Renumérote des cues (ordre donné) : start, start + increment… L'unicité finale est vérifiée
// avant toute modification ; l'application passe par des numéros vides pour éviter les
// collisions transitoires (1 → 2, 2 → 3).
class RenumberCuesCommand final : public ICommand {
public:
    RenumberCuesCommand(std::vector<CueId> ids, qint64 start, qint64 increment);
    QString text() const override;
    Result<void> apply(ModelMutator& m) override;
    Result<void> revert(ModelMutator& m) override;

private:
    Result<void> assign(ModelMutator& m, const std::vector<Cue>& target);

    std::vector<CueId> m_ids;
    qint64 m_start;
    qint64 m_increment;
    std::vector<Cue> m_before;
};

// Plus grand numéro entier du projet, plus « increment » (numérotation des nouvelles cues) ;
// le suivant libre si celui-ci est déjà pris.
CueNumber nextFreeNumber(const Project& project, int increment = 1);

// Opérations de la liste des cues. Chaque fabrique lit l'état courant, vérifie les entrées et
// renvoie une commande (une étape d'annulation), les cues à sélectionner ensuite, et des
// remarques à signaler à l'opérateur (cibles retirées, numéros changés).
struct ListEdit {
    std::unique_ptr<ICommand> command;
    std::vector<CueId> select;
    QStringList notes;
};
using ListEditResult = Result<ListEdit>;

// Disposition des cues créées par un dépôt de fichiers.
enum class FileDropLayout { Independent, SequentialGroup, ParallelGroup };

namespace edit {
// Nouveaux UUID ; cibles internes au fragment remappées ; cibles externes gardées si elles
// existent dans le projet, retirées sinon ; numéro déjà pris remplacé par le prochain libre.
ListEditResult paste(const Project& p, const CueFragment& fragment, const ContainerRef& parent, int index);
// Copie juste après la dernière des cues sélectionnées, dans son conteneur.
ListEditResult duplicate(const Project& p, const std::vector<CueId>& ids);
// Nouveau groupe séquentiel à la place de la première cue, contenant les cues dans l'ordre d'affichage.
ListEditResult group(const Project& p, const std::vector<CueId>& ids);
// Les enfants remontent à la place du groupe, puis le groupe est supprimé.
ListEditResult ungroup(const Project& p, CueId group, ReferencePolicy policy);
// Remarque ajoutée quand une cue en Auto-Continue ou Auto-Follow entre dans un groupe parallèle
// ou en sort : son enchaînement y est ignoré (règle R7), ou s'applique de nouveau.
ListEditResult move(const Project& p, const std::vector<CueId>& ids, const ContainerRef& parent, CueId before);
// Cues visibles (filtre de la liste) ; nulle : toutes. Sert à choisir la voisine sautée.
using CueVisibility = std::function<bool(CueId)>;
// Monter / descendre d'un cran dans leur conteneur, toutes dans le même conteneur : chaque suite
// contiguë saute la sœur visible voisine. Une seule étape d'annulation, UUID conservés. Refusé
// si rien ne bouge (déjà en haut ou en bas).
ListEditResult moveUp(const Project& p, const std::vector<CueId>& ids, const CueVisibility& visible = {});
ListEditResult moveDown(const Project& p, const std::vector<CueId>& ids, const CueVisibility& visible = {});
// Entrer à la fin du groupe visible qui précède la première cue, ou sortir du groupe parent
// (juste après lui). Mêmes remarques que move (enchaînement et groupe parallèle).
ListEditResult intoPreviousGroup(const Project& p, const std::vector<CueId>& ids, const CueVisibility& visible = {});
ListEditResult outOfGroup(const Project& p, const std::vector<CueId>& ids);
// Une cue par fichier, du type qui lit son genre de média (reconnu par le contenu, voir
// ICueType::acceptsMedia), juste avant « before » (à la fin si nul), éventuellement dans un
// nouveau groupe. Ordre : tri naturel par nom de fichier (« 2 » avant « 10 »). Nom de la cue :
// nom du fichier sans sa dernière extension. Une seule étape d'annulation. Refusé, sans rien
// créer, si un fichier n'est lu par aucun type ou si l'emplacement n'existe plus.
struct DroppedFile {
    QString path;
    MediaKind kind = MediaKind::Audio;
};
ListEditResult createFromFiles(const Project& p, std::vector<DroppedFile> files, FileDropLayout layout,
                               const ContainerRef& parent, CueId before);
// Relie des cues à de nouveaux fichiers (fichiers manquants retrouvés) : une seule étape
// d'annulation ; le nom des cues ne change pas.
ListEditResult relinkMedia(const Project& p, const std::map<CueId, QString>& paths);
ListEditResult renumber(const Project& p, const std::vector<CueId>& ids, qint64 start, qint64 increment);
ListEditResult colorMany(const Project& p, const std::vector<CueId>& ids, CueColor color);
ListEditResult enabledMany(const Project& p, const std::vector<CueId>& ids, bool enabled);
} // namespace edit

} // namespace cueba
