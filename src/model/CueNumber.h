#pragma once

#include "core/Result.h"

#include <QString>
#include <QStringView>

#include <compare>

namespace cueba {

// Numéro de cue : libellé modifiable, jamais utilisé comme identifiant.
// Syntaxe : vide, ou segments séparés par '.', chaque segment non vide et composé
// uniquement de lettres ASCII et de chiffres (ex. « 1 », « 1.2.1 », « 1a », « A.3 »).
// Ordre : tri naturel (suites de chiffres comparées numériquement, lettres sans tenir compte
// de la casse), départagé par le texte exact pour rester total et déterministe.
class CueNumber {
public:
    CueNumber() = default;

    // Retire les espaces de début et de fin, puis valide la syntaxe.
    static Result<CueNumber> parse(QStringView text);

    const QString& text() const { return m_text; }
    bool isEmpty() const { return m_text.isEmpty(); }

    // Clé d'unicité : deux numéros de même clé ne peuvent coexister dans un projet.
    QString uniquenessKey() const { return m_text.toLower(); }

    friend bool operator==(const CueNumber&, const CueNumber&) = default;
    friend std::strong_ordering operator<=>(const CueNumber& a, const CueNumber& b);

private:
    explicit CueNumber(QString text) : m_text(std::move(text)) {}
    QString m_text;
};

} // namespace cueba
