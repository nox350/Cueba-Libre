#pragma once

#include <QString>

namespace cueba {

// Tri naturel des noms (« 2 Ouverture » avant « 10 Final ») : les suites de chiffres ASCII sont
// comparées comme des nombres, le reste selon la langue, sans tenir compte de la casse. Même
// résultat sur tous les systèmes et dans toutes les langues, y compris la langue « C », où
// QCollator::setNumericMode est ignoré par Qt (constaté sur GitHub Actions, 2026-12-11).
// Négatif si a vient avant b, positif après, 0 seulement pour deux chaînes identiques.
int naturalCompare(const QString& a, const QString& b);

} // namespace cueba
