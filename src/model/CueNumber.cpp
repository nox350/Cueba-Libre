#include "model/CueNumber.h"

#include <QList>

#include <algorithm>

namespace cueba {

namespace {

bool isAsciiDigit(QChar c) { return c >= u'0' && c <= u'9'; }
bool isAsciiLetter(QChar c) { return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z'); }

// Compare deux suites de chiffres par valeur numérique, sans limite de longueur.
std::strong_ordering compareDigitRuns(QStringView a, QStringView b)
{
    auto stripZeros = [](QStringView s) {
        qsizetype i = 0;
        while (i + 1 < s.size() && s[i] == u'0')
            ++i;
        return s.mid(i);
    };
    a = stripZeros(a);
    b = stripZeros(b);
    if (a.size() != b.size())
        return a.size() <=> b.size();
    const int c = a.compare(b);
    return c <=> 0;
}

// Compare un segment par suites successives : chiffres (numérique) < lettres (sans casse).
std::strong_ordering compareSegments(QStringView a, QStringView b)
{
    qsizetype i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const bool aDigit = isAsciiDigit(a[i]);
        const bool bDigit = isAsciiDigit(b[j]);
        qsizetype ie = i, je = j;
        while (ie < a.size() && isAsciiDigit(a[ie]) == aDigit)
            ++ie;
        while (je < b.size() && isAsciiDigit(b[je]) == bDigit)
            ++je;
        if (aDigit != bDigit)
            return aDigit ? std::strong_ordering::less : std::strong_ordering::greater;
        const QStringView ra = a.sliced(i, ie - i);
        const QStringView rb = b.sliced(j, je - j);
        const std::strong_ordering c = aDigit
            ? compareDigitRuns(ra, rb)
            : (ra.compare(rb, Qt::CaseInsensitive) <=> 0);
        if (c != 0)
            return c;
        i = ie;
        j = je;
    }
    return (a.size() - i) <=> (b.size() - j);
}

} // namespace

Result<CueNumber> CueNumber::parse(QStringView input)
{
    const QString text = input.trimmed().toString();
    if (text.isEmpty())
        return CueNumber();

    for (const QStringView segment : QStringView(text).split(u'.')) {
        if (segment.isEmpty())
            return Error{ErrorCode::InvalidArgument,
                         QStringLiteral("Numéro de cue « %1 » invalide : segment vide.").arg(text)};
        for (const QChar c : segment) {
            if (!isAsciiDigit(c) && !isAsciiLetter(c))
                return Error{ErrorCode::InvalidArgument,
                             QStringLiteral("Numéro de cue « %1 » invalide : caractère « %2 » non autorisé "
                                            "(lettres, chiffres et « . » seulement).")
                                 .arg(text, c)};
        }
    }
    return CueNumber(text);
}

std::strong_ordering operator<=>(const CueNumber& a, const CueNumber& b)
{
    const auto sa = QStringView(a.m_text).split(u'.');
    const auto sb = QStringView(b.m_text).split(u'.');
    if (a.isEmpty() || b.isEmpty()) {
        if (a.isEmpty() && b.isEmpty())
            return std::strong_ordering::equal;
        return a.isEmpty() ? std::strong_ordering::less : std::strong_ordering::greater;
    }
    const qsizetype n = std::min(sa.size(), sb.size());
    for (qsizetype k = 0; k < n; ++k) {
        const std::strong_ordering c = compareSegments(sa[k], sb[k]);
        if (c != 0)
            return c;
    }
    if (sa.size() != sb.size())
        return sa.size() <=> sb.size();
    return a.m_text.compare(b.m_text, Qt::CaseSensitive) <=> 0;
}

} // namespace cueba
