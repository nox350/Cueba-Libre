#include "media_library/MediaProbeService.h"

#include "audio/SourceReader.h"

#include <QFileInfo>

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
        m_queue.push_back(path);
    }
    m_wake.notify_one();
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
        QString path;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_stop || !m_queue.empty(); });
            if (m_stop)
                return;
            path = m_queue.front();
            m_queue.pop_front();
            m_queued.erase(path);
        }
        const QFileInfo file(path);
        Entry entry;
        entry.info.path = path;
        if (!file.exists() || !file.isFile()) {
            entry.info.status = MediaFileInfo::Status::Missing;
            entry.info.error = QStringLiteral("Fichier introuvable : « %1 ».").arg(path);
        } else {
            entry.size = file.size();
            entry.modified = file.lastModified();
            {
                std::lock_guard lock(m_mutex);
                const auto it = m_cache.find(path);
                if (it != m_cache.end() && it->second.size == entry.size && it->second.modified == entry.modified
                    && it->second.info.status != MediaFileInfo::Status::Missing)
                    continue; // inchangé : rien à relire, rien à signaler
            }
            const auto info = audio::probe(path);
            const auto count = info.ok() ? audio::exactFrameCount(path) : Result<audio::FrameCount>(info.error());
            if (!info.ok() || !count.ok()) {
                entry.info.status = MediaFileInfo::Status::Unreadable;
                entry.info.error = (info.ok() ? count.error() : info.error()).message;
            } else {
                entry.info.status = MediaFileInfo::Status::Ready;
                entry.info.sampleRate = info.value().sampleRate;
                entry.info.channels = info.value().channels;
                entry.info.codec = info.value().codec;
                entry.info.durationFromHeader = count.value().fromHeader;
                if (count.value().sampleRate > 0)
                    entry.info.duration = MediaTime(count.value().frames * 1000000 / count.value().sampleRate);
            }
        }
        bool changed = true;
        {
            std::lock_guard lock(m_mutex);
            ++m_probes;
            const auto it = m_cache.find(path);
            if (it != m_cache.end()) {
                const MediaFileInfo& old = it->second.info;
                changed = old.status != entry.info.status || old.duration != entry.info.duration
                          || old.channels != entry.info.channels || old.error != entry.info.error;
            }
            m_cache[path] = entry;
        }
        if (changed)
            notify(entry.info);
    }
}

} // namespace cueba::media
