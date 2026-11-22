#include "TimeText.h"

#include <QRegularExpression>

namespace cueba::ui {

QString formatDuration(Duration d)
{
    const qint64 total = d.count();
    const qint64 seconds = total / 1000000;
    qint64 micros = total % 1000000;
    QString frac;
    if (micros > 0) {
        frac = QString::number(micros).rightJustified(6, QLatin1Char('0'));
        while (frac.endsWith(QLatin1Char('0')))
            frac.chop(1);
        frac.prepend(QLatin1Char(','));
    }
    const qint64 h = seconds / 3600, m = (seconds / 60) % 60, s = seconds % 60;
    if (h > 0)
        return QStringLiteral("%1:%2:%3%4").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0')).arg(frac);
    if (m > 0)
        return QStringLiteral("%1:%2%3").arg(m).arg(s, 2, 10, QLatin1Char('0')).arg(frac);
    return QString::number(s) + frac;
}

Result<Duration> parseDuration(const QString& text)
{
    static const QRegularExpression re(QStringLiteral(R"(^(?:(?:(\d+):)?(\d+):)?(\d+)(?:[.,](\d{1,6}))?\s*s?$)"));
    const QString t = text.trimmed();
    if (t.isEmpty())
        return Duration(0);
    const auto m = re.match(t);
    if (!m.hasMatch())
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Durée « %1 » invalide : utilisez des secondes (1,5), ou m:ss (1:05,25).").arg(t)};
    for (int i = 1; i <= 3; ++i)
        if (m.captured(i).size() > 10)
            return Error{ErrorCode::InvalidArgument, QStringLiteral("Durée « %1 » trop longue (1 000 heures au plus).").arg(t)};
    const qint64 h = m.captured(1).toLongLong(), min = m.captured(2).toLongLong(), s = m.captured(3).toLongLong();
    if ((m.hasCaptured(2) && s >= 60) || (m.hasCaptured(1) && min >= 60))
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Durée « %1 » invalide : minutes et secondes vont de 0 à 59.").arg(t)};
    const qint64 frac = m.captured(4).leftJustified(6, QLatin1Char('0')).toLongLong();
    constexpr qint64 kMaxSeconds = 1000LL * 3600; // 1 000 heures
    const qint64 seconds = h * 3600 + min * 60 + s;
    if (seconds > kMaxSeconds)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Durée « %1 » trop longue (1 000 heures au plus).").arg(t)};
    return Duration(seconds * 1000000 + frac);
}

} // namespace cueba::ui
