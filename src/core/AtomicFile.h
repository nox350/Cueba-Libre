#pragma once

#include "core/Result.h"

#include <QByteArray>
#include <QString>

namespace cueba {

// Écrit d'abord un fichier temporaire du même dossier, le force sur le disque, puis le renomme
// atomiquement : le fichier cible est soit l'ancien, soit le nouveau complet, jamais partiel.
// Utilisée pour le projet et les préférences.
Result<void> writeFileAtomically(const QString& path, const QByteArray& data);

} // namespace cueba
