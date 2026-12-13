#include "engine/EngineHost.h"

#include "log/Log.h"

#include <QCoreApplication>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <utility>

namespace cueba {

namespace {

const char* eventName(EngineEvent::Type type)
{
    switch (type) {
    case EngineEvent::Type::PreWaitStarted: return "pré-attente";
    case EngineEvent::Type::Started: return "démarrée";
    case EngineEvent::Type::Finished: return "terminée";
    case EngineEvent::Type::PostWaitStarted: return "post-attente";
    case EngineEvent::Type::Stopped: return "arrêtée";
    case EngineEvent::Type::Skipped: return "ignorée (désactivée)";
    case EngineEvent::Type::Ignored: return "ignorée (déjà en cours)";
    case EngineEvent::Type::Warning: return "avertissement";
    case EngineEvent::Type::Error: return "erreur";
    case EngineEvent::Type::Panic: return "PANIC";
    case EngineEvent::Type::Paused: return "en pause";
    case EngineEvent::Type::Resumed: return "reprise";
    }
    return "?";
}

} // namespace

void EngineWakeupStats::add(Duration lateness)
{
    lateness = std::max(lateness, Duration(0));
    ++count;
    total += lateness;
    worst = std::max(worst, lateness);
    if (lateness >= lateThreshold)
        ++late;
}

bool EngineWakeupStats::shouldDetail(ClockTime now, int& undetailed)
{
    if (lastDetail && now - *lastDetail < detailInterval) {
        ++notDetailed;
        return false;
    }
    undetailed = std::exchange(notDetailed, 0);
    lastDetail = now;
    return true;
}

// File d'opérations et état du thread moteur. post(), call() et stop() s'appellent depuis le
// thread propriétaire ; tout le reste vit dans le thread moteur (loop()). Le gestionnaire
// d'événements du moteur ne fait que collecter : il ne rappelle jamais le moteur. Les événements
// collectés partent après chaque opération.
class EngineHost::Worker final {
public:
    Worker(EngineHost* host, std::shared_ptr<const ExecutorRegistry> executors, std::shared_ptr<const IClock> clock)
        : m_host(host), m_clockHolder(clock ? std::move(clock) : std::make_shared<SteadyClock>()), m_clock(*m_clockHolder),
          m_engine(m_clock, std::move(executors))
    {
        m_engine.setEventHandler([this](const EngineEvent& e) { m_pending.push_back(e); });
    }

    // Dépose une tâche ; elle s'exécutera dans le thread moteur, dans l'ordre de dépôt.
    void post(std::function<void()> job)
    {
        {
            const std::lock_guard lock(m_mutex);
            m_jobs.push_back(std::move(job));
        }
        m_wake.notify_one();
    }

    // Dépose une tâche et attend qu'elle soit faite (jamais depuis le thread moteur).
    void call(std::function<void()> job)
    {
        std::promise<void> done;
        post([&job, &done] {
            job();
            done.set_value();
        });
        done.get_future().wait();
    }

    // Fin de loop() une fois les tâches déjà déposées faites.
    void stop()
    {
        {
            const std::lock_guard lock(m_mutex);
            m_stopping = true;
        }
        m_wake.notify_one();
    }

    // Corps du thread moteur : tâches dans l'ordre, sinon attente de la prochaine échéance du
    // moteur. Arrondie au-dessus à la milliseconde : le moteur n'est jamais réveillé avant
    // l'échéance ; un réveil en retard ne décale rien, car les enchaînements suivent le temps
    // logique. Un réveil anticipé (permis par le système) refait simplement l'attente.
    void loop()
    {
        std::unique_lock lock(m_mutex);
        for (;;) {
            if (!m_jobs.empty()) {
                std::function<void()> job = std::move(m_jobs.front());
                m_jobs.pop_front();
                lock.unlock();
                job();
                lock.lock();
                continue;
            }
            if (m_stopping)
                return;
            if (!m_deadline) {
                m_wake.wait(lock);
                continue;
            }
            const ClockTime now = m_clock.now();
            if (now >= *m_deadline) {
                const ClockTime deadline = *m_deadline;
                lock.unlock();
                noteWakeup(now, deadline);
                run([](CueEngine& e) { e.tick(); });
                lock.lock();
                continue;
            }
            m_wake.wait_for(lock, std::chrono::ceil<std::chrono::milliseconds>(*m_deadline - now));
        }
    }

    void run(const std::function<void(CueEngine&)>& operation)
    {
        operation(m_engine);
        publish();
        reschedule();
    }

    void fail(const QString& message)
    {
        qCWarning(lcEngine).noquote() << message;
        QMetaObject::invokeMethod(m_host, [host = m_host, message] { emit host->operationFailed(message); },
                                  Qt::QueuedConnection);
    }

    void notifyPlayhead(CueId playhead)
    {
        QMetaObject::invokeMethod(m_host, [host = m_host, playhead] { emit host->playheadAdvanced(playhead); },
                                  Qt::QueuedConnection);
    }

    void setProject(std::shared_ptr<const Project> project)
    {
        m_project = project;
        run([&project](CueEngine& e) { e.setProject(std::move(project)); });
    }

    const EngineWakeupStats& wakeups() const { return m_wakeups; }

    void noteWakeup(ClockTime now, ClockTime deadline)
    {
        const Duration lateness = now - deadline;
        m_wakeups.add(lateness);
        int undetailed = 0;
        if (lateness < EngineWakeupStats::lateThreshold || !m_wakeups.shouldDetail(now, undetailed))
            return;
        QString text = QStringLiteral("Réveil du moteur de cues en retard de %1 ms (critère D5 : moins de %2 ms)")
                           .arg(QString::number(lateness.count() / 1000.0, 'f', 2))
                           .arg(EngineWakeupStats::lateThreshold.count() / 1000);
        if (undetailed > 0)
            text += QStringLiteral(" ; %1 autre(s) retard(s) non détaillé(s) depuis la ligne précédente").arg(undetailed);
        qCWarning(lcEngine).noquote() << text;
    }

    void logWakeups() const
    {
        if (m_wakeups.count == 0)
            return;
        const auto ms = [](Duration d) { return QString::number(d.count() / 1000.0, 'f', 2); };
        const QString text = QStringLiteral("Réveils du moteur de cues : %1, retard moyen %2 ms, maximal %3 ms, "
                                            "%4 de %5 ms ou plus (critère D5)")
                                 .arg(m_wakeups.count)
                                 .arg(ms(m_wakeups.total / m_wakeups.count), ms(m_wakeups.worst))
                                 .arg(m_wakeups.late)
                                 .arg(EngineWakeupStats::lateThreshold.count() / 1000);
        if (m_wakeups.late > 0)
            qCWarning(lcEngine).noquote() << text;
        else
            qCInfo(lcEngine).noquote() << text;
    }


private:
    void publish()
    {
        for (const EngineEvent& e : m_pending) {
            const bool problem = e.type == EngineEvent::Type::Error || e.type == EngineEvent::Type::Warning
                                 || e.type == EngineEvent::Type::Panic;
            const Cue* cue = m_project && !e.cue.isNull() ? m_project->findCue(e.cue) : nullptr;
            const QString text = QStringLiteral("Cue %1 : %2%3")
                                     .arg(cue ? QStringLiteral("« %1 » (%2)").arg(cueLabel(*cue), e.cue.toString())
                                              : e.cue.isNull() ? QStringLiteral("—") : e.cue.toString(),
                                          QString::fromUtf8(eventName(e.type)),
                                          e.message.isEmpty() ? QString() : QStringLiteral(" — ") + e.message);
            if (problem)
                qCWarning(lcEngine).noquote() << text;
            else
                qCInfo(lcEngine).noquote() << text;
        }
        EngineStatus status;
        status.playhead = m_engine.playhead();
        for (const auto& [cue, state] : m_engine.activeStates())
            status.active.emplace(cue, state);
        status.failures = m_engine.failurePoints();
        // Rien de neuf (relevé périodique d'une cue Audio, par exemple) : rien n'est envoyé à
        // l'interface, qui n'est pas réveillée cent fois par seconde pour rien.
        if (m_pending.empty() && m_published && status == m_lastStatus)
            return;
        m_lastStatus = status;
        m_published = true;
        QMetaObject::invokeMethod(
            m_host,
            [host = m_host, events = std::exchange(m_pending, {}), status = std::move(status)]() mutable {
                host->m_status = std::move(status);
                for (const EngineEvent& e : events)
                    emit host->eventOccurred(e);
                emit host->statusChanged();
            },
            Qt::QueuedConnection);
    }

    // Appelé dans le thread moteur, hors verrou ; loop() lit l'échéance sous verrou, dans le même
    // thread : aucune course.
    void reschedule() { m_deadline = m_engine.nextWakeup(); }

    EngineHost* m_host;
    std::shared_ptr<const IClock> m_clockHolder;
    const IClock& m_clock;
    CueEngine m_engine;
    std::optional<ClockTime> m_deadline; // prochaine échéance du moteur (thread moteur seulement)
    std::mutex m_mutex;                  // protège m_jobs et m_stopping
    std::condition_variable m_wake;
    std::deque<std::function<void()>> m_jobs;
    bool m_stopping = false;
    EngineWakeupStats m_wakeups;
    std::vector<EngineEvent> m_pending;
    EngineStatus m_lastStatus;
    bool m_published = false;
    std::shared_ptr<const Project> m_project; // pour nommer les cues dans le journal
};

EngineHost::EngineHost(std::shared_ptr<const ExecutorRegistry> executors, QObject* parent)
    : EngineHost(std::move(executors), nullptr, parent)
{
}

EngineHost::EngineHost(std::shared_ptr<const ExecutorRegistry> executors, std::shared_ptr<const IClock> clock, QObject* parent)
    : QObject(parent)
{
    m_worker = std::make_unique<Worker>(this, std::move(executors), std::move(clock));
    m_thread.reset(QThread::create([w = m_worker.get()] { w->loop(); }));
    m_thread->setObjectName(QStringLiteral("cueba-engine"));
    m_thread->start(QThread::TimeCriticalPriority);
}

EngineHost::~EngineHost()
{
    m_worker->call([w = m_worker.get()] {
        w->run([](CueEngine& e) { e.stopAll(); });
        w->logWakeups();
    });
    m_worker->stop();
    m_thread->wait();
}

void EngineHost::post(std::function<void(CueEngine&)> operation)
{
    m_worker->post([w = m_worker.get(), op = std::move(operation)] { w->run(op); });
}

void EngineHost::setProject(std::shared_ptr<const Project> project)
{
    m_worker->post([w = m_worker.get(), project = std::move(project)] { w->setProject(project); });
}

void EngineHost::setPlayhead(CueId cue)
{
    post([cue](CueEngine& e) { e.setPlayhead(cue); });
}

void EngineHost::go()
{
    m_worker->post(
        [w = m_worker.get()] {
            Result<void> result;
            CueId playhead;
            w->run([&](CueEngine& e) {
                result = e.go();
                playhead = e.playhead();
            });
            if (!result.ok())
                w->fail(result.error().message);
            else
                w->notifyPlayhead(playhead);
        });
}

void EngineHost::start(CueId cue)
{
    post([cue](CueEngine& e) { e.start(cue); });
}

void EngineHost::stop(CueId cue)
{
    post([cue](CueEngine& e) { e.stop(cue); });
}

void EngineHost::stopAll()
{
    post([](CueEngine& e) { e.stopAll(); });
}

void EngineHost::panic(Duration fade)
{
    post([fade](CueEngine& e) { e.panic(fade); });
}

void EngineHost::pause(CueId cue)
{
    post([cue](CueEngine& e) { e.pause(cue); });
}

void EngineHost::resume(CueId cue)
{
    post([cue](CueEngine& e) { e.resume(cue); });
}

void EngineHost::pauseAll()
{
    post([](CueEngine& e) { e.pauseAll(); });
}

void EngineHost::resumeAll()
{
    post([](CueEngine& e) { e.resumeAll(); });
}

void EngineHost::restart(CueId cue)
{
    post([cue](CueEngine& e) { e.restart(cue); });
}

void EngineHost::seek(CueId cue, Duration position)
{
    postChecked([cue, position](CueEngine& e) { return e.seek(cue, position); });
}

void EngineHost::startAt(CueId cue, MediaPoint at)
{
    postChecked([cue, at](CueEngine& e) { return e.startAt(cue, at); });
}

void EngineHost::restartAtFailure(CueId cue, Duration before)
{
    postChecked([cue, before](CueEngine& e) { return e.restartAtFailure(cue, before); });
}

void EngineHost::postChecked(std::function<Result<void>(CueEngine&)> operation)
{
    m_worker->post([w = m_worker.get(), op = std::move(operation)] {
        Result<void> result;
        w->run([&](CueEngine& e) { result = op(e); });
        if (!result.ok())
            w->fail(result.error().message);
    });
}

EngineWakeupStats EngineHost::wakeupStats() const
{
    EngineWakeupStats stats;
    m_worker->call([w = m_worker.get(), &stats] { stats = w->wakeups(); });
    return stats;
}

CueRunState EngineHost::state(CueId cue) const
{
    const auto it = m_status.active.find(cue);
    return it == m_status.active.end() ? CueRunState::Idle : it->second;
}

void EngineHost::sync()
{
    // Les opérations déposées avant celle-ci sont traitées ; leurs publications sont déjà dans la
    // file de ce thread, et sont livrées par le traitement des événements qui suit.
    m_worker->call([] {});
    QCoreApplication::sendPostedEvents(this);
}

} // namespace cueba
