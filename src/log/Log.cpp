#include "log/Log.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>

#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

namespace cueba {

Q_LOGGING_CATEGORY(lcApp, "cueba.app")
Q_LOGGING_CATEGORY(lcUi, "cueba.ui")
Q_LOGGING_CATEGORY(lcCommands, "cueba.commands")
Q_LOGGING_CATEGORY(lcProject, "cueba.project")
Q_LOGGING_CATEGORY(lcEngine, "cueba.engine")
Q_LOGGING_CATEGORY(lcAudio, "cueba.audio")

namespace log {

namespace {

const char* levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return "DEBUG";
    case QtInfoMsg: return "INFO ";
    case QtWarningMsg: return "WARN ";
    case QtCriticalMsg: return "ERROR";
    case QtFatalMsg: return "FATAL";
    }
    return "?    ";
}

const QString kFilePrefix = QStringLiteral("cueba-libre-");
const QString kFileSuffix = QStringLiteral(".log");

} // namespace

QString formatLine(QtMsgType type, const char* category, const QString& message, const QDateTime& when)
{
    QString text = message;
    text.replace(QLatin1Char('\n'), QStringLiteral("\n    "));
    return QStringLiteral("%1 %2 %3: %4\n")
        .arg(when.toOffsetFromUtc(when.offsetFromUtc()).toString(Qt::ISODateWithMs),
             QLatin1String(levelName(type)), QLatin1String(category && *category ? category : "default"), text);
}

QString defaultDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/cueba-libre/logs");
}

struct FileLogger::Impl {
    QFile file;
    QtMessageHandler previous = nullptr;
    std::mutex mutex;
    std::condition_variable wake;    // nouvelles lignes ou arrêt
    std::condition_variable drained; // file vidée et écrite
    std::deque<QByteArray> queue;
    std::uint64_t queued = 0;
    std::uint64_t written = 0;
    bool stopping = false;
    bool writeErrorReported = false;
    std::thread writer;

    void run()
    {
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [&] { return stopping || !queue.empty(); });
            std::deque<QByteArray> batch;
            batch.swap(queue);
            lock.unlock();
            bool ok = true;
            for (const QByteArray& line : batch)
                ok = file.write(line) == line.size() && ok;
            ok = file.flush() && ok;
            // Pas de journalisation ici : elle reviendrait dans ce même journal.
            if (!ok && !writeErrorReported) {
                writeErrorReported = true;
                std::fprintf(stderr, "Cueba - Libre : écriture du journal impossible (%s).\n",
                             qPrintable(file.errorString()));
            }
            lock.lock();
            written += batch.size();
            drained.notify_all();
            if (stopping && queue.empty())
                return;
        }
    }

    void waitWritten(std::unique_lock<std::mutex>& lock)
    {
        const std::uint64_t target = queued;
        drained.wait(lock, [&] { return written >= target; });
    }
};

namespace {

// Instance active, protégée par g_instanceMutex (le gestionnaire peut être appelé de tout thread).
std::mutex g_instanceMutex;
FileLogger::Impl* g_instance = nullptr;

void messageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    QtMessageHandler previous = nullptr;
    {
        std::lock_guard guard(g_instanceMutex);
        if (FileLogger::Impl* impl = g_instance) {
            previous = impl->previous;
            const QByteArray line =
                formatLine(type, context.category, message, QDateTime::currentDateTime()).toUtf8();
            std::unique_lock lock(impl->mutex);
            impl->queue.push_back(line);
            ++impl->queued;
            impl->wake.notify_one();
            // Une erreur grave doit être sur disque avant de rendre la main (un arrêt peut suivre).
            if ((type == QtCriticalMsg || type == QtFatalMsg) && std::this_thread::get_id() != impl->writer.get_id())
                impl->waitWritten(lock);
        }
    }
    if (previous)
        previous(type, context, message);
}

void removeOldSessions(QDir dir, int keep)
{
    const QStringList files = dir.entryList({kFilePrefix + QLatin1Char('*') + kFileSuffix}, QDir::Files, QDir::Name);
    // Les noms commencent par un horodatage : l'ordre alphabétique est l'ordre chronologique.
    for (qsizetype i = 0; i + keep < files.size(); ++i)
        dir.remove(files[i]);
}

} // namespace

Result<std::unique_ptr<FileLogger>> FileLogger::start(const FileLogOptions& options)
{
    {
        std::lock_guard guard(g_instanceMutex);
        if (g_instance)
            return Error{ErrorCode::InvalidState, QStringLiteral("Un journal fichier est déjà actif.")};
    }
    QDir dir(options.directory);
    if (!dir.mkpath(QStringLiteral(".")))
        return Error{ErrorCode::IoError,
                     QStringLiteral("Impossible de créer le dossier du journal « %1 ».").arg(options.directory)};

    const QString name = kFilePrefix + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"))
                         + QStringLiteral("-%1").arg(QCoreApplication::applicationPid()) + kFileSuffix;
    auto impl = std::make_unique<Impl>();
    impl->file.setFileName(dir.filePath(name));
    if (!impl->file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return Error{ErrorCode::IoError, QStringLiteral("Impossible d'ouvrir le journal « %1 » : %2")
                                             .arg(impl->file.fileName(), impl->file.errorString())};
    removeOldSessions(dir, std::max(1, options.keepSessions));

    Impl* raw = impl.get();
    raw->writer = std::thread([raw] { raw->run(); });
    {
        std::lock_guard guard(g_instanceMutex);
        if (g_instance) { // démarrage concurrent
            {
                std::lock_guard lock(raw->mutex);
                raw->stopping = true;
            }
            raw->wake.notify_one();
            raw->writer.join();
            return Error{ErrorCode::InvalidState, QStringLiteral("Un journal fichier est déjà actif.")};
        }
        g_instance = raw;
        raw->previous = qInstallMessageHandler(messageHandler);
    }
    return std::unique_ptr<FileLogger>(new FileLogger(std::move(impl)));
}

FileLogger::FileLogger(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

FileLogger::~FileLogger()
{
    {
        std::lock_guard guard(g_instanceMutex);
        qInstallMessageHandler(m_impl->previous);
        g_instance = nullptr;
    }
    {
        std::lock_guard lock(m_impl->mutex);
        m_impl->stopping = true;
    }
    m_impl->wake.notify_one();
    m_impl->writer.join();
    m_impl->file.close();
}

QString FileLogger::filePath() const { return m_impl->file.fileName(); }

void FileLogger::flush()
{
    std::unique_lock lock(m_impl->mutex);
    m_impl->waitWritten(lock);
}

} // namespace log
} // namespace cueba
