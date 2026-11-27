#pragma once

#include "core/Clock.h"

#include <QString>

namespace cueba {

// « mm:ss.t » (dixième de seconde, arrondi vers le bas) ; « h:mm:ss.t » à partir d'une heure.
// Temps de lecture affichés (interface) et notés au journal (moteurs), au même format.
QString formatClock(Duration d);

} // namespace cueba
