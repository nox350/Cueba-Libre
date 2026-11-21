#pragma once

#include <QJsonValue>

#include <cmath>
#include <optional>

namespace cueba {

// Lit un entier JSON exact (le JSON ne connaît que des nombres flottants) ; refuse les
// valeurs non entières ou hors de la plage exactement représentable (±2^53).
inline std::optional<qint64> jsonInteger(const QJsonValue& v)
{
    if (!v.isDouble())
        return std::nullopt;
    const double d = v.toDouble();
    constexpr double kMaxExact = 9007199254740992.0; // 2^53
    if (!std::isfinite(d) || std::fabs(d) > kMaxExact || std::trunc(d) != d)
        return std::nullopt;
    return static_cast<qint64>(d);
}

} // namespace cueba
