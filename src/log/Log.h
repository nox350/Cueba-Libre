#pragma once

#include "core/Result.h"

#include <QDateTime>
#include <QLoggingCategory>
#include <QString>

#include <memory>

// Journal de l'application : catégories Qt (qCInfo(cueba::lcEngine) << …) et écriture dans un
// fichier par session, par un thread dédié. Les messages critiques et fatals sont écrits de
// façon synchrone avant le retour de l'appel.
//
// Ne jamais journaliser depuis un callback audio temps réel : l'appel prend un verrou et alloue.

namespace cueba {

Q_DECLARE_LOGGING_CATEGORY(lcApp)
Q_DECLARE_LOGGING_CATEGORY(lcUi)
Q_DECLARE_LOGGING_CATEGORY(lcCommands)
Q_DECLARE_LOGGING_CATEGORY(lcProject)
Q_DECLARE_LOGGING_CATEGORY(lcEngine)
Q_DECLARE_LOGGING_CATEGORY(lcAudio)

namespace log {

// Ligne de journal : « 2026-11-22T14:03:12.345+01:00 WARN  cueba.commands: message ». Les
// retours à la ligne du message sont indentés pour qu'une entrée reste lisible.
QString formatLine(QtMsgType type, const char* category, const QString& message, const QDateTime& when);

// Dossier par défaut : $XDG_STATE_HOME/cueba-libre/logs (~/.local/state/cueba-libre/logs).
QString defaultDirectory();

struct FileLogOptions {
    QString directory = defaultDirectory();
    int keepSessions = 20; // fichiers de session conservés (le plus récent compris), au moins 1
};

// Journal fichier de la session. Une seule instance active à la fois ; elle installe le
// gestionnaire de messages Qt à sa création et rétablit le précédent à sa destruction. Les
// messages continuent aussi d'aller au gestionnaire précédent (stderr par défaut).
class FileLogger {
public:
    static Result<std::unique_ptr<FileLogger>> start(const FileLogOptions& options = {});
    ~FileLogger();
    FileLogger(const FileLogger&) = delete;
    FileLogger& operator=(const FileLogger&) = delete;

    QString filePath() const;
    // Attend que tout ce qui a été journalisé avant l'appel soit écrit dans le fichier.
    void flush();

    struct Impl;

private:
    explicit FileLogger(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace log
} // namespace cueba
