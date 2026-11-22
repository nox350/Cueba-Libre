#pragma once

#include "model/Cue.h"
#include "model/CueType.h"

#include <QColor>

#include <QIcon>

namespace cueba::ui {

// Icônes des types de cues, dessinées par le programme (aucune ressource graphique tierce).
// Type inconnu : point d'interrogation.
QIcon cueTypeIcon(const CueTypeId& type);
// Couleurs de cues : valeur affichée, pastille, nom français. CueColor::None : pas de couleur.
QColor cueColorValue(CueColor color);
QIcon colorChip(CueColor color);
QString cueColorName(CueColor color);
inline constexpr CueColor kAllCueColors[] = {CueColor::None,  CueColor::Red,  CueColor::Orange, CueColor::Yellow,
                                             CueColor::Green, CueColor::Blue, CueColor::Purple};

// Marque de la tête de lecture (prochaine cue lancée par GO).
QIcon playheadIcon();

} // namespace cueba::ui
