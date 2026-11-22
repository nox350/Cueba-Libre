#include "model/Cue.h"

#include <array>
#include <utility>

namespace cueba {

namespace {
template <typename E, size_t N>
std::optional<E> fromTable(const std::array<std::pair<E, const char16_t*>, N>& table, QStringView text)
{
    for (const auto& [value, name] : table)
        if (text == QStringView(name))
            return value;
    return std::nullopt;
}
template <typename E, size_t N>
QString toTable(const std::array<std::pair<E, const char16_t*>, N>& table, E v)
{
    for (const auto& [value, name] : table)
        if (value == v)
            return QString::fromUtf16(name);
    return {};
}

constexpr std::array<std::pair<CueColor, const char16_t*>, 7> kColors{{
    {CueColor::None, u"none"},     {CueColor::Red, u"red"},   {CueColor::Orange, u"orange"},
    {CueColor::Yellow, u"yellow"}, {CueColor::Green, u"green"}, {CueColor::Blue, u"blue"},
    {CueColor::Purple, u"purple"},
}};
constexpr std::array<std::pair<ContinueMode, const char16_t*>, 3> kContinue{{
    {ContinueMode::DoNotContinue, u"none"},
    {ContinueMode::AutoContinue, u"autoContinue"},
    {ContinueMode::AutoFollow, u"autoFollow"},
}};
} // namespace

QString toString(CueColor color) { return toTable(kColors, color); }
std::optional<CueColor> cueColorFromString(QStringView text) { return fromTable(kColors, text); }
QString toString(ContinueMode mode) { return toTable(kContinue, mode); }
std::optional<ContinueMode> continueModeFromString(QStringView text) { return fromTable(kContinue, text); }

Cue::Cue(CueId id, CueTypeId type, std::unique_ptr<CueParams> params)
    : m_id(id), m_type(std::move(type)), m_params(std::move(params))
{
    if (!m_params)
        qFatal("Cue : paramètres nuls");
}

Cue::Cue(const Cue& o)
    : number(o.number), name(o.name), color(o.color), description(o.description), notes(o.notes),
      enabled(o.enabled), media(o.media), targets(o.targets), preWait(o.preWait), postWait(o.postWait),
      continueMode(o.continueMode), m_id(o.m_id), m_type(o.m_type), m_params(o.m_params->clone()),
      m_children(o.m_children)
{
}

Cue& Cue::operator=(const Cue& o)
{
    if (this != &o) {
        Cue copy(o);
        *this = std::move(copy);
    }
    return *this;
}

void Cue::setParams(std::unique_ptr<CueParams> params)
{
    if (!params)
        qFatal("Cue::setParams : paramètres nuls");
    m_params = std::move(params);
}

Cue Cue::withId(CueId id) const
{
    Cue copy(id, m_type, m_params->clone());
    copy.number = number;
    copy.name = name;
    copy.color = color;
    copy.description = description;
    copy.notes = notes;
    copy.enabled = enabled;
    copy.media = media;
    copy.targets = targets;
    copy.preWait = preWait;
    copy.postWait = postWait;
    copy.continueMode = continueMode;
    return copy;
}

bool operator==(const Cue& a, const Cue& b)
{
    return a.m_id == b.m_id && a.m_type == b.m_type && a.m_children == b.m_children
        && a.m_params->equals(*b.m_params) && a.number == b.number && a.name == b.name
        && a.color == b.color && a.description == b.description && a.notes == b.notes
        && a.enabled == b.enabled && a.media == b.media && a.targets == b.targets
        && a.preWait == b.preWait && a.postWait == b.postWait && a.continueMode == b.continueMode;
}

QString cueLabel(const Cue& cue)
{
    const QString n = cue.number.text();
    if (!n.isEmpty() && !cue.name.isEmpty())
        return n + QLatin1Char(' ') + cue.name;
    if (!n.isEmpty())
        return n;
    if (!cue.name.isEmpty())
        return cue.name;
    return QStringLiteral("(sans nom)");
}

} // namespace cueba
