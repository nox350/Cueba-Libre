#include "media_library/MediaProbeService.h"

#include "audio/SourceReader.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSet>

#ifdef __linux__
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace cueba::media {

MediaProbeService::MediaProbeService() : m_thread([this] { run(); }) {}

MediaProbeService::~MediaProbeService()
{
    setListener(nullptr);
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    m_thread.join(); // un sondage en cours se termine d'abord (au pire, un décompte complet)
}

void MediaProbeService::request(const QString& path)
{
    if (path.isEmpty())
        return;
    {
        std::lock_guard lock(m_mutex);
        if (!m_queued.insert(path).second)
            return; // déjà en attente
        m_queue.push_back({path, {}, {}});
    }
    m_wake.notify_one();
}

void MediaProbeService::inspect(const QString& path, std::function<void(const MediaFileInfo&)> done)
{
    {
        std::lock_guard lock(m_mutex);
        m_queue.push_back({path, std::move(done), {}});
    }
    m_wake.notify_one();
}

void MediaProbeService::findFiles(const QString& folder, const QStringList& names,
                                  std::function<void(std::map<QString, QStringList>)> done)
{
    Job job;
    job.task = [folder, names, done = std::move(done)] {
        std::map<QString, QStringList> found;
        const QSet<QString> wanted(names.begin(), names.end());
        QDirIterator it(folder, QDir::Files | QDir::NoDotAndDotDot | QDir::Readable, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (const QString name = it.fileName(); wanted.contains(name))
                found[name] << QDir::cleanPath(path);
        }
        for (auto& [name, paths] : found)
            paths.sort(); // ordre stable
        done(std::move(found));
    };
    {
        std::lock_guard lock(m_mutex);
        m_queue.push_back(std::move(job));
    }
    m_wake.notify_one();
}

QStringList MediaProbeService::readableExtensions() const
{
    static const QStringList list = audio::readableExtensions(); // ne change pas pendant l'exécution
    return list;
}

std::optional<MediaFileInfo> MediaProbeService::cached(const QString& path) const
{
    std::lock_guard lock(m_mutex);
    const auto it = m_cache.find(path);
    return it == m_cache.end() ? std::nullopt : std::optional<MediaFileInfo>(it->second.info);
}

void MediaProbeService::setListener(std::function<void(const MediaFileInfo&)> listener)
{
    std::lock_guard lock(m_listenerMutex);
    m_listener = std::move(listener);
}

int MediaProbeService::probesDone() const
{
    std::lock_guard lock(m_mutex);
    return m_probes;
}

void MediaProbeService::notify(const MediaFileInfo& info)
{
    std::lock_guard lock(m_listenerMutex);
    if (m_listener)
        m_listener(info);
}

void MediaProbeService::run()
{
#ifdef __linux__
    // Priorité basse pour ce seul fil (sous Linux, nice s'applique au thread).
    (void)setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);
#endif
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_stop || !m_queue.empty(); });
            if (m_stop)
                return; // les examens en attente sont abandonnés : personne ne les attend plus
            job = std::move(m_queue.front());
            m_queue.pop_front();
            if (!job.done && !job.task)
                m_queued.erase(job.path);
        }
        if (job.task)
            job.task();
        else
            process(job);
    }
}

void MediaProbeService::store(const Entry& entry)
{
    bool changed = true;
    {
        std::lock_guard lock(m_mutex);
        ++m_probes;
        const auto it = m_cache.find(entry.info.path);
        if (it != m_cache.end()) {
            const MediaFileInfo& old = it->second.info;
            changed = old.status != entry.info.status || old.kind != entry.info.kind || old.duration != entry.info.duration
                      || old.durationPending != entry.info.durationPending || old.channels != entry.info.channels
                      || old.error != entry.info.error;
        }
        m_cache[entry.info.path] = entry;
    }
    if (changed)
        notify(entry.info);
}

void MediaProbeService::process(const Job& job)
{
    const QString& path = job.path;
    const QFileInfo file(path);
    Entry entry;
    entry.info.path = path;
    if (path.isEmpty() || !file.exists()) {
        entry.info.status = MediaFileInfo::Status::Missing;
        entry.info.error = QStringLiteral("Fichier introuvable : « %1 ».").arg(path);
    } else if (file.isDir()) {
        entry.info.error = QStringLiteral("« %1 » est un dossier : déposez les fichiers qu'il contient.").arg(file.fileName());
    } else {
        entry.size = file.size();
        entry.modified = file.lastModified();
        std::optional<MediaFileInfo> known;
        {
            std::lock_guard lock(m_mutex);
            const auto it = m_cache.find(path);
            if (it != m_cache.end() && it->second.size == entry.size && it->second.modified == entry.modified
                && it->second.info.status != MediaFileInfo::Status::Missing && !it->second.info.durationPending)
                known = it->second.info;
        }
        if (known) { // inchangé : rien à relire, mais un examen reçoit toujours sa réponse
            if (job.done)
                job.done(*known);
            return;
        }
        // Genre du média, par le contenu.
        const auto streams = audio::probeStreams(path);
        if (!streams.ok()) {
            entry.info.error = QStringLiteral("« %1 » n'est pas un fichier audio ou vidéo lisible (contenu non reconnu).")
                                   .arg(file.fileName());
        } else if (streams.value().hasVideo) {
            entry.info.status = MediaFileInfo::Status::Ready;
            entry.info.kind = MediaFileInfo::Kind::Video;
        } else if (streams.value().isImage) {
            entry.info.status = MediaFileInfo::Status::Ready;
            entry.info.kind = MediaFileInfo::Kind::Image;
        } else if (!streams.value().hasAudio) {
            entry.info.error = QStringLiteral("« %1 » ne contient aucun son.").arg(file.fileName());
        } else {
            entry.info.kind = MediaFileInfo::Kind::Audio;
            entry.info.hasCoverArt = streams.value().hasCoverArt;
            const auto info = audio::probe(path);
            const auto header = info.ok() ? audio::headerFrameCount(path) : Result<std::optional<std::int64_t>>(info.error());
            if (!info.ok() || !header.ok()) {
                entry.info.error = QStringLiteral("« %1 » : son illisible (%2).")
                                       .arg(file.fileName(), (info.ok() ? header.error() : info.error()).message);
            } else {
                entry.info.status = MediaFileInfo::Status::Ready;
                entry.info.sampleRate = info.value().sampleRate;
                entry.info.channels = info.value().channels;
                entry.info.codec = info.value().codec;
                if (const auto frames = header.value(); frames && entry.info.sampleRate > 0) {
                    entry.info.durationFromHeader = true;
                    entry.info.duration = MediaTime(*frames * 1000000 / entry.info.sampleRate);
                } else {
                    entry.info.durationPending = true; // décompte complet ci-dessous
                }
            }
        }
    }
    store(entry);
    if (job.done)
        job.done(entry.info);
    if (entry.info.durationPending) {
        // Durée exacte par décompte complet (MP3, AAC, Opus, Vorbis…).
        const auto counted = audio::countFrames(path);
        entry.info.durationPending = false;
        if (counted.ok())
            entry.info.duration = MediaTime(counted.value() * 1000000 / entry.info.sampleRate);
        else {
            entry.info.status = MediaFileInfo::Status::Unreadable;
            entry.info.error = QStringLiteral("« %1 » : son illisible (%2).").arg(file.fileName(), counted.error().message);
        }
        store(entry);
    }
}

} // namespace cueba::media
