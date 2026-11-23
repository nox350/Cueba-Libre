#include "PlaybackText.h"

#include <algorithm>

namespace cueba::ui {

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

std::optional<Duration> passLength(const AudioParams& params, const std::optional<MediaFileInfo>& info)
{
    if (!info || info->status != MediaFileInfo::Status::Ready || !info->duration)
        return std::nullopt;
    const Duration file(info->duration->count());
    const Duration end = params.out ? std::min(*params.out, file) : file;
    return std::max(end - params.in, Duration(0));
}

QString audioDurationText(const QString& file, const AudioParams& params, const std::optional<MediaFileInfo>& info,
                          bool probing)
{
    if (file.isEmpty())
        return {};
    if (!info || info->durationPending)
        return probing || info ? QStringLiteral("sondage…") : QStringLiteral("inconnue");
    switch (info->status) {
    case MediaFileInfo::Status::Missing: return QStringLiteral("fichier introuvable");
    case MediaFileInfo::Status::Unreadable: return QStringLiteral("illisible");
    case MediaFileInfo::Status::Ready: break;
    }
    const auto pass = passLength(params, info);
    if (!pass)
        return QStringLiteral("inconnue");
    if (params.loop.count == 0)
        return QStringLiteral("∞ (passe de %1)").arg(formatClock(*pass));
    if (params.loop.count == 1)
        return formatClock(*pass);
    return QStringLiteral("%1 × %2").arg(params.loop.count).arg(formatClock(*pass));
}

QString PlaybackTimes::text() const
{
    QString s = formatClock(elapsed) + QStringLiteral(" / ")
                + (remaining ? QStringLiteral("−") + formatClock(*remaining) : QStringLiteral("−?"));
    if (passes != 1)
        s += QStringLiteral(" · passage %1/%2").arg(pass).arg(passes == 0 ? QStringLiteral("∞") : QString::number(passes));
    return s;
}

PlaybackTimes playbackTimes(const AudioParams& params, std::optional<Duration> pass, const PlaybackSnapshot& snapshot)
{
    PlaybackTimes t;
    t.passes = params.loop.count;
    t.pass = snapshot.loopIndex + 1;
    const Duration position(snapshot.position.count());
    if (t.passes == 0) { // infini : la passe en cours
        t.elapsed = position;
        if (pass) {
            t.remaining = std::max(*pass - position, Duration(0));
            if (pass->count() > 0)
                t.fraction = std::clamp(double(position.count()) / double(pass->count()), 0.0, 1.0);
        }
        return t;
    }
    t.elapsed = (pass ? *pass * snapshot.loopIndex : Duration(0)) + position;
    if (!pass && snapshot.loopIndex > 0)
        t.elapsed = position; // sans longueur de passe, seul le temps de la passe est sûr
    if (pass) {
        t.total = *pass * t.passes;
        t.remaining = std::max(*t.total - t.elapsed, Duration(0));
        if (t.total->count() > 0)
            t.fraction = std::clamp(double(t.elapsed.count()) / double(t.total->count()), 0.0, 1.0);
    }
    return t;
}

} // namespace cueba::ui
