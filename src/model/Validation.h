#pragma once

#include "core/Id.h"

#include <QString>

#include <vector>

namespace cueba {

class Project;
class Cue;

enum class IssueSeverity { Warning, Error };
enum class IssueKind {
    UnknownType,
    InvalidTarget,
    MissingTarget,
    InvalidParams,
    NotAContainer,
    TriggerCycle,
    IgnoredContinuation, // continuation d'un enfant de groupe parallèle (ignorée à l'exécution)
};

struct ValidationIssue {
    CueId cue;
    IssueKind kind;
    IssueSeverity severity;
    QString message; // français, destiné à l'opérateur
};

// Contrôles d'une cue : type connu, cibles existantes, enfants autorisés, règles du type.
// Une cue ayant au moins un problème de gravité Error ne doit pas être exécutée.
std::vector<ValidationIssue> validateCue(const Project& project, const Cue& cue);

// Boucles de déclenchement (statique) : une cue en déclenche une autre si elle la cible avec
// un type « déclencheur » (Start), si c'est son groupe parent qui la contient, ou si elle
// enchaîne (auto-continue / auto-follow) vers la cue suivante. Chaque cycle est renvoyé
// comme une liste de cues.
std::vector<std::vector<CueId>> findTriggerCycles(const Project& project);

// Tous les contrôles : validateCue pour chaque cue, plus un avertissement par cue
// appartenant à une boucle de déclenchement.
std::vector<ValidationIssue> validateProject(const Project& project);

bool hasErrors(const std::vector<ValidationIssue>& issues);

} // namespace cueba
