#pragma once

// Bibliothèque multimédia : sondage des fichiers dans un seul fil de travail, de priorité basse
// (nice 10 sous Linux) pour ne jamais concurrencer le décodage de la lecture. Cache en mémoire par
// chemin, taille et date de modification. La lecture (GO) ne l'attend jamais : le moteur audio
// ouvre ses fichiers lui-même.

#include "media_api/IMediaProbe.h"

#include <QDateTime>

#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace cueba::media {

class MediaProbeService final : public IMediaProbe {
public:
    MediaProbeService();
    ~MediaProbeService() override;
    MediaProbeService(const MediaProbeService&) = delete;
    MediaProbeService& operator=(const MediaProbeService&) = delete;

    void request(const QString& path) override;
    std::optional<MediaFileInfo> cached(const QString& path) const override;
    void setListener(std::function<void(const MediaFileInfo&)> listener) override;
    void inspect(const QString& path, std::function<void(const MediaFileInfo&)> done) override;
    void findFiles(const QString& folder, const QStringList& names,
                   std::function<void(std::map<QString, QStringList>)> done) override;

    QStringList readableExtensions() const override;

    // Sondages faits par décodage ou lecture d'en-tête (tests : cache effectif).
    int probesDone() const;

private:
    struct Entry {
        MediaFileInfo info;
        qint64 size = -1;
        QDateTime modified;
    };
    struct Job {
        QString path;
        std::function<void(const MediaFileInfo&)> done; // examen (inspect) ; vide : simple sondage
        std::function<void()> task;                      // autre travail (recherche de fichiers)
    };
    void run();
    void process(const Job& job);
    void store(const Entry& entry);
    void notify(const MediaFileInfo& info);

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Job> m_queue;
    std::set<QString> m_queued;
    std::map<QString, Entry> m_cache;
    bool m_stop = false;
    int m_probes = 0;
    std::mutex m_listenerMutex; // tenu pendant l'appel : setListener(nul) attend la fin d'un appel en cours
    std::function<void(const MediaFileInfo&)> m_listener;
    std::thread m_thread;
};

} // namespace cueba::media
