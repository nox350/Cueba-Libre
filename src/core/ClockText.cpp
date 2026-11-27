#include "core/ClockText.h"

#include <cstdlib>

namespace cueba {

QString formatClock(Duration d)
{
    const bool negative = d.count() < 0;
    const std::int64_t tenths = std::abs(d.count()) / 100000;
    const std::int64_t seconds = tenths / 10;
    const QString body = seconds >= 3600
                             ? QStringLiteral("%1:%2:%3.%4")
                                   .arg(seconds / 3600)
                                   .arg((seconds / 60) % 60, 2, 10, QLatin1Char('0'))
                                   .arg(seconds % 60, 2, 10, QLatin1Char('0'))
                                   .arg(tenths % 10)
                             : QStringLiteral("%1:%2.%3")
                                   .arg(seconds / 60, 2, 10, QLatin1Char('0'))
                                   .arg(seconds % 60, 2, 10, QLatin1Char('0'))
                                   .arg(tenths % 10);
    return negative ? QStringLiteral("−") + body : body;
}

} // namespace cueba
