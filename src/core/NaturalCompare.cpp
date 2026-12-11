#include "core/NaturalCompare.h"

namespace cueba {

namespace {

bool isAsciiDigit(QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); }

qsizetype runEnd(const QString& s, qsizetype i, bool digits)
{
    while (i < s.size() && isAsciiDigit(s[i]) == digits)
        ++i;
    return i;
}

} // namespace

int naturalCompare(const QString& a, const QString& b)
{
    qsizetype i = 0, j = 0;
    int tieBreak = 0; // zéros de tête (« 01 » et « 1 ») : départagés à la fin seulement
    while (i < a.size() && j < b.size()) {
        const bool digitsA = isAsciiDigit(a[i]), digitsB = isAsciiDigit(b[j]);
        const qsizetype endA = runEnd(a, i, digitsA), endB = runEnd(b, j, digitsB);
        if (digitsA && digitsB) {
            qsizetype za = i, zb = j; // sans les zéros de tête
            while (za < endA - 1 && a[za] == QLatin1Char('0'))
                ++za;
            while (zb < endB - 1 && b[zb] == QLatin1Char('0'))
                ++zb;
            const qsizetype lenA = endA - za, lenB = endB - zb;
            if (lenA != lenB)
                return lenA < lenB ? -1 : 1;
            if (const int c = QStringView(a).sliced(za, lenA).compare(QStringView(b).sliced(zb, lenB)); c != 0)
                return c;
            if (tieBreak == 0 && (endA - i) != (endB - j))
                tieBreak = (endA - i) < (endB - j) ? -1 : 1;
        } else {
            const QString partA = a.sliced(i, endA - i).toCaseFolded();
            const QString partB = b.sliced(j, endB - j).toCaseFolded();
            if (const int c = QString::localeAwareCompare(partA, partB); c != 0)
                return c;
            if (const int c = partA.compare(partB); c != 0) // langue « C » ou équivalence de la langue
                return c;
        }
        i = endA;
        j = endB;
    }
    if (i < a.size() || j < b.size())
        return i < a.size() ? 1 : -1; // le plus court (préfixe de l'autre) d'abord
    if (tieBreak != 0)
        return tieBreak;
    return a.compare(b); // ne diffèrent que par la casse : ordre stable et déterministe
}

} // namespace cueba
