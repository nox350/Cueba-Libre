#include "core/AtomicFile.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <unistd.h>
#endif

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
#ifdef Q_OS_UNIX
    // QSaveFile de Qt 6.12 appelle déjà fdatasync avant le renommage (vérifié avec strace) ;
    // cet appel explicite garantit la même durabilité quelle que soit la version de Qt.
    if (::fsync(file.handle()) != 0) {
        file.cancelWriting();
        return Error{ErrorCode::IoError, QStringLiteral("Impossible de forcer « %1 » sur le disque.").arg(path)};
    }
#endif
    if (!file.commit())
        return Error{ErrorCode::IoError, QStringLiteral("Impossible de finaliser « %1 » : %2").arg(path, file.errorString())};
#ifdef Q_OS_UNIX
    // Rend le renommage lui-même durable.
    const QByteArray dir = QFile::encodeName(QFileInfo(path).absolutePath());
    const int fd = ::open(dir.constData(), O_RDONLY | O_DIRECTORY);
    if (fd >= 0) {
        ::fsync(fd);
        ::close(fd);
    }
#endif
    return {};
}

} // namespace cueba
