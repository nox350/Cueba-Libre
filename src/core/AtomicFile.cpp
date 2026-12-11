#include "core/AtomicFile.h"

#include "core/FileSync.h"

#include <QFileInfo>
#include <QSaveFile>

namespace cueba {

Result<void> writeFileAtomically(const QString& path, const QByteArray& data)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return Error{ErrorCode::IoError, QStringLiteral("Impossible d'écrire « %1 » : %2").arg(path, file.errorString())};
    if (file.write(data) != data.size() || !file.flush()) {
        file.cancelWriting();
        return Error{ErrorCode::IoError, QStringLiteral("Écriture de « %1 » incomplète : %2").arg(path, file.errorString())};
    }
    // QSaveFile de Qt 6.12 appelle déjà fdatasync avant le renommage sous Linux (vérifié avec
    // strace) ; cet appel explicite garantit la même durabilité quels que soient Qt et le système.
    if (!flushFileToDisk(file)) {
        file.cancelWriting();
        return Error{ErrorCode::IoError, QStringLiteral("Impossible de forcer « %1 » sur le disque.").arg(path)};
    }
    if (!file.commit())
        return Error{ErrorCode::IoError, QStringLiteral("Impossible de finaliser « %1 » : %2").arg(path, file.errorString())};
    // Rend le renommage lui-même durable.
    syncDirectory(QFileInfo(path).absolutePath());
    return {};
}

} // namespace cueba
