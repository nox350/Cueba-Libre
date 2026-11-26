#pragma once

#include "model/Project.h"

#include <vector>

namespace cueba {

// Sous-arbres de cues détachés d'un projet (copier, coller, dupliquer, glisser-déposer).
struct CueFragmentNode {
    Cue cue;                     // sans enfants (voir Cue::withId)
    std::vector<CueId> children; // identifiants des enfants, dans l'ordre
};
struct CueFragment {
    std::vector<CueFragmentNode> nodes; // préordre : chaque racine suivie de ses descendants
    std::vector<CueId> roots;           // dans l'ordre d'affichage
    // Sorties audio logiques visées par ces cues (collage dans un autre projet : voir
    // InsertFragmentCommand). Peut être vide (dépôt de fichiers : sorties du projet même).
    std::vector<AudioOutputDef> audioOutputs;
};

// Sorties audio logiques utilisées par une cue (selon son type ; aucune pour un type inconnu).
std::vector<AudioOutputDefId> audioOutputsUsedBy(const Cue& cue, const CueTypeRegistry& types);

// Cues données, sans celles dont un ancêtre est aussi donné, dans l'ordre d'affichage du projet.
// Les identifiants inconnus sont ignorés.
std::vector<CueId> displayOrderRoots(const Project& project, const std::vector<CueId>& ids);

// Copie des sous-arbres des cues données (racines selon displayOrderRoots).
CueFragment extractFragment(const Project& project, const std::vector<CueId>& ids);

} // namespace cueba
