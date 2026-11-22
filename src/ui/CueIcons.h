#pragma once

#include "model/CueType.h"

#include <QIcon>

namespace cueba::ui {

// Icônes des types de cues, dessinées par le programme (aucune ressource graphique tierce).
// Type inconnu : point d'interrogation.
QIcon cueTypeIcon(const CueTypeId& type);
// Marque de la tête de lecture (prochaine cue lancée par GO).
QIcon playheadIcon();

} // namespace cueba::ui
