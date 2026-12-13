#pragma once

// Enchaînements vus depuis la cue qui démarre (0.3.1, décision de l'auteur) : la même règle que le
// moteur (CueEngine::continueAfter, R1), lue sur le projet, sans rien exécuter. Sert à la colonne
// « Départ » de la liste et au réglage « Départ de cette cue » de l'inspecteur.

#include "model/Project.h"

#include <optional>

namespace cueba {

// La cue dont l'enchaînement lancerait « cue » : la sœur précédente la plus proche qui démarre
// (les sœurs désactivées sont sautées, comme par le moteur). Vide : « cue » est la première de son
// conteneur, ou introuvable.
std::optional<CueId> previousStarter(const Project& project, CueId cue);

struct AutoStart {
    CueId from;              // cue précédente qui lance celle-ci
    ContinueMode mode;       // AutoContinue (pendant la précédente) ou AutoFollow (à sa fin)
    bool bySequentialGroup;  // imposé par un groupe séquentiel (la précédente n'a pas d'enchaînement)
};

// Comment « cue » démarre sans GO, ou vide si elle attend un GO (ou si elle est désactivée, ou
// lancée avec les autres par un groupe parallèle). Les cues invalides au moment de l'exécution ne
// sont pas prises en compte ici.
std::optional<AutoStart> autoStartOf(const Project& project, CueId cue);

} // namespace cueba
