#pragma once

#include "core/Clock.h"
#include "core/Result.h"

#include <QString>

namespace cueba::ui {

// Durées affichées et saisies en secondes, à la française : « 1,5 », « 1:05,25 », « 1:00:00 ».
// La saisie accepte la virgule ou le point, un « s » final, et jusqu'à 6 décimales.
QString formatDuration(Duration d);
Result<Duration> parseDuration(const QString& text);

} // namespace cueba::ui
