#pragma once

// Durabilité des écritures, selon le système (étape de portabilité). Un seul endroit pour les
// appels propres à chaque système : écriture atomique du projet et des préférences, regroupement.

#include <QString>

class QFileDevice;

namespace cueba {

// Force sur le disque le contenu d'un fichier ouvert en écriture (déjà vidé par flush()).
// Linux : fsync. macOS : fcntl(F_FULLFSYNC), qui vide aussi le cache du disque (fsync seul ne le
// fait pas sous macOS), puis fsync si le système de fichiers le refuse. Windows : FlushFileBuffers.
// Faux si le système refuse.
bool flushFileToDisk(QFileDevice& file);

// Rend durables les entrées créées ou renommées dans un dossier (fsync du dossier, Linux et macOS).
// Sans effet sous Windows : un dossier ne s'y force pas sur le disque de cette façon ; le
// renommage final de QSaveFile y passe par MoveFileEx, journalisé par NTFS.
void syncDirectory(const QString& path);

// Demande au système d'oublier les pages en cache d'un fichier, pour qu'une relecture vienne du
// disque. Linux seulement (posix_fadvise) ; sans effet ailleurs. Ce n'est qu'une demande (K28).
void dropFileCache(QFileDevice& file);

} // namespace cueba
