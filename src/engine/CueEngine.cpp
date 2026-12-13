#include "engine/CueEngine.h"

#include "core/ClockText.h"
#include "model/BuiltinCueTypes.h"
#include "model/Validation.h"

#include <map>
#include <unordered_set>

namespace cueba {

namespace {
// Ordres groupés (K47) : tout ce qu'une action du moteur fait faire aux médias (départs d'un GO,
// pauses et reprises de « Tout en pause », arrêts…) est appliqué d'un bloc par chaque sortie :
// deux cues lancées ensemble partent au même échantillon.
class OrderGroup {
public:
    explicit OrderGroup(const ExecutorRegistry& registry) : m_registry(registry)
    {
        m_registry.forEach([](const ICueExecutor& e) { e.beginGroup(); });
    }
    ~OrderGroup()
    {
        m_registry.forEach([](const ICueExecutor& e) { e.endGroup(); });
    }
    OrderGroup(const OrderGroup&) = delete;
    OrderGroup& operator=(const OrderGroup&) = delete;

private:
    const ExecutorRegistry& m_registry;
};
} // namespace

class CueEngine::Record final : public RunContext {
public:
    Record(CueEngine& e, RunId id, RunId parent, std::shared_ptr<const Project> p, const Cue& cue)
        : engine(e), id(id), parent(parent), snapshot(std::move(p)), cueRef(cue)
    {
    }

    const Cue& cue() const override { return cueRef; }
    const Project& project() const override { return *snapshot; }
    ClockTime now() const override { return engine.m_now; }

    TaskId schedule(Duration delay, std::function<void()> task) override
    {
        return scheduleShared(delay, std::make_shared<std::function<void()>>(std::move(task)));
    }
    // La fonction est partagée avec le planificateur : une pause peut la retirer puis la
    // reprogrammer avec son temps restant.
    TaskId scheduleShared(Duration delay, std::shared_ptr<std::function<void()>> fn)
    {
        const RunId self = id;
        CueEngine& e = engine;
        auto holder = std::make_shared<TaskId>(0);
        const ClockTime due = e.m_now + std::max(delay, Duration(0));
        const TaskId t = e.m_scheduler.schedule(due, [&e, self, holder, fn] {
            if (Record* r = e.find(self)) {
                r->tasks.erase(*holder);
                (*fn)();
            }
        });
        *holder = t;
        tasks.emplace(t, PendingTask{due, fn});
        return t;
    }
    void cancel(TaskId t) override
    {
        engine.m_scheduler.cancel(t);
        tasks.erase(t);
    }
    void finish() override { engine.requestEnd(id, EngineEvent::Type::Finished); }
    void interrupt() override { engine.requestEnd(id, EngineEvent::Type::Stopped); }
    bool startChild(CueId child) override { return engine.trigger(child, snapshot, id); }
    size_t activeChildren() const override { return children; }
    void trigger(CueId target) override { engine.trigger(target, snapshot, 0); }
    void stop(CueId target) override
    {
        CueEngine& e = engine;
        e.m_scheduler.schedule(e.m_now, [&e, target] { e.stopNow(target); });
    }
    void warn(const QString& message) override { engine.emitEvent(EngineEvent::Type::Warning, cueRef.id(), message); }
    void fail(const QString& message) override
    {
        if (failure.isEmpty())
            failure = message;
        engine.requestEnd(id, EngineEvent::Type::Error);
    }
    void failAt(const QString& message, MediaPoint where) override
    {
        if (!failedAt)
            failedAt = where;
        fail(message);
    }
    std::optional<MediaPoint> startPoint() const override { return start; }

    CueEngine& engine;
    const RunId id;
    const RunId parent;
    const std::shared_ptr<const Project> snapshot;
    const Cue& cueRef; // dans snapshot, donc stable
    CueRunState state = CueRunState::PreWait;
    std::unique_ptr<ICueRun> run;
    struct PendingTask {
        ClockTime due;
        std::shared_ptr<std::function<void()>> fn;
    };
    std::map<TaskId, PendingTask> tasks;
    // Pause : tâches retirées du planificateur, avec leur temps restant.
    struct SuspendedTask {
        Duration remaining;
        std::shared_ptr<std::function<void()>> fn;
        bool isContinue;
    };
    std::vector<SuspendedTask> suspended;
    bool paused = false;
    CueRunState stateBeforePause = CueRunState::Running;
    QString failure; // message d'un échec (RunContext::fail)
    std::optional<MediaPoint> failedAt; // position de l'échec (RunContext::failAt)
    std::optional<MediaPoint> start;    // « Lancer à… » / relance après un échec
    bool finishing = false;
    bool ending = false;
    ContinueMode continuation = ContinueMode::DoNotContinue; // continuation effective (voir trigger)
    bool continued = false;                                   // Auto-Continue déjà déclenché
    TaskId continueTask = 0;                                  // tâche Auto-Continue en attente
    size_t children = 0;                                      // enfants actifs
};

CueEngine::CueEngine(const IClock& clock, std::shared_ptr<const ExecutorRegistry> executors)
    : m_clock(clock), m_executors(std::move(executors))
{
}

CueEngine::~CueEngine() = default;

void CueEngine::setProject(std::shared_ptr<const Project> project)
{
    // Positions d'échec : oubliées pour un autre projet, une cue supprimée ou modifiée.
    if (!project || !m_project || project->id() != m_project->id()) {
        m_failures.clear();
    } else {
        std::erase_if(m_failures, [&](const auto& entry) {
            const Cue* before = m_project->findCue(entry.first);
            const Cue* after = project->findCue(entry.first);
            return !before || !after || !(*before == *after);
        });
    }
    m_project = std::move(project);
}

QString CueEngine::labelOf(CueId cue) const
{
    const Cue* c = m_project ? m_project->findCue(cue) : nullptr;
    return c ? cueLabel(*c) : cue.toString();
}

Result<void> CueEngine::seek(CueId cue, Duration position)
{
    const OrderGroup group(*m_executors);
    pump();
    const auto it = m_byCue.find(cue);
    if (it == m_byCue.end())
        return Error{ErrorCode::InvalidState, QStringLiteral("La cue « %1 » ne joue pas : pas de déplacement.").arg(labelOf(cue))};
    Record* rec = find(it->second);
    if (rec->state == CueRunState::PreWait || (rec->paused && rec->stateBeforePause == CueRunState::PreWait))
        return Error{ErrorCode::InvalidState,
                     QStringLiteral("La cue « %1 » n'a pas encore commencé (pré-attente) : pas de déplacement.").arg(labelOf(cue))};
    if (!rec->run || rec->ending || rec->finishing || rec->state == CueRunState::PostWait)
        return Error{ErrorCode::InvalidState, QStringLiteral("La cue « %1 » se termine : pas de déplacement.").arg(labelOf(cue))};
    auto r = rec->run->seek(position);
    pump();
    return r;
}

Result<void> CueEngine::startAt(CueId cue, MediaPoint at)
{
    const OrderGroup group(*m_executors);
    pump();
    const Cue* c = m_project ? m_project->findCue(cue) : nullptr;
    if (!c)
        return Error{ErrorCode::NotFound, QStringLiteral("Cue introuvable : rien n'est lancé.")};
    const auto* params = c->paramsAs<AudioParams>();
    if (!params)
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("« Lancer à… » ne concerne que les cues Audio (« %1 »).").arg(cueLabel(*c))};
    if (m_byCue.count(cue))
        return Error{ErrorCode::InvalidState,
                     QStringLiteral("La cue « %1 » est déjà en cours : utilisez « Aller à ».").arg(cueLabel(*c))};
    if (at.position < Duration(0))
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Position avant le Début : rien n'est lancé.")};
    if (params->out && at.position >= *params->out - params->in)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Position au-delà de la Fin (%1) : rien n'est lancé.")
                                                     .arg(formatClock(*params->out - params->in))};
    at.pass = std::max(at.pass, 0);
    if (params->loop.count > 0)
        at.pass = std::min(at.pass, params->loop.count - 1);
    const bool started = trigger(cue, m_project, 0, at);
    pump();
    if (!started)
        return Error{ErrorCode::InvalidState, QStringLiteral("La cue « %1 » n'a pas été lancée (voir le journal).").arg(cueLabel(*c))};
    return {};
}

Result<void> CueEngine::restartAtFailure(CueId cue, Duration before)
{
    const auto it = m_failures.find(cue);
    if (it == m_failures.end())
        return Error{ErrorCode::NotFound, QStringLiteral("Aucune position d'échec connue pour « %1 ».").arg(labelOf(cue))};
    MediaPoint at = it->second;
    at.position = std::max(at.position - std::max(before, Duration(0)), Duration(0)); // borné au Début
    return startAt(cue, at);
}
void CueEngine::setEventHandler(std::function<void(const EngineEvent&)> handler) { m_handler = std::move(handler); }
void CueEngine::setPlayhead(CueId cue)
{
    m_playhead = cue;
    prepareGoSet(cue); // préchargement de ce qui partira au prochain GO
}

void CueEngine::prepareGoSet(CueId first)
{
    if (!m_project || first.isNull() || !m_project->findCue(first))
        return;
    std::vector<const Cue*> set;
    // Une cue et ce que ses groupes lancent avec elle.
    std::function<void(const Cue&)> collect = [&](const Cue& c) {
        if (set.size() >= kMaxPreparedPerGo || !c.enabled)
            return;
        set.push_back(&c);
        const auto* group = c.paramsAs<GroupParams>();
        const std::vector<CueId>* children = group ? m_project->childrenOf(ContainerRef::group(c.id())) : nullptr;
        if (!children)
            return;
        for (const CueId& id : *children) {
            const Cue* child = m_project->findCue(id);
            if (!child || !child->enabled)
                continue;
            collect(*child);
            if (group->mode == GroupMode::Sequential)
                break; // seule la première part avec le groupe
        }
    };
    const Cue* c = m_project->findCue(first);
    collect(*c);
    // Puis la chaîne d'enchaînements (même règle que la tête de lecture, R8).
    const auto location = m_project->locationOf(first);
    const auto& siblings = *m_project->childrenOf(location->parent);
    for (size_t i = static_cast<size_t>(location->index); c && c->enabled && c->continueMode != ContinueMode::DoNotContinue
                                                         && set.size() < kMaxPreparedPerGo;) {
        size_t j = i + 1;
        while (j < siblings.size() && !m_project->findCue(siblings[j])->enabled)
            ++j;
        if (j >= siblings.size())
            break;
        i = j;
        c = m_project->findCue(siblings[i]);
        collect(*c);
    }
    for (const Cue* cue : set)
        if (const ICueExecutor* e = m_executors->find(cue->type()))
            e->prepare(*cue, *m_project);
}

CueEngine::Record* CueEngine::find(RunId id) const
{
    const auto it = m_runs.find(id);
    return it == m_runs.end() ? nullptr : it->second.get();
}

CueRunState CueEngine::state(CueId cue) const
{
    const auto it = m_byCue.find(cue);
    return it == m_byCue.end() ? CueRunState::Idle : find(it->second)->state;
}

std::vector<std::pair<CueId, CueRunState>> CueEngine::activeStates() const
{
    std::vector<std::pair<CueId, CueRunState>> out;
    out.reserve(m_byCue.size());
    for (const auto& [cue, run] : m_byCue)
        out.emplace_back(cue, find(run)->state);
    return out;
}

void CueEngine::emitEvent(EngineEvent::Type type, CueId cue, const QString& message)
{
    if (m_handler)
        m_handler(EngineEvent{type, cue, m_now, message});
}

Result<void> CueEngine::go()
{
    const OrderGroup group(*m_executors);
    pump(); // ce qui était dû avant ce GO passe d'abord
    if (!m_project || m_playhead.isNull() || !m_project->findCue(m_playhead))
        return Error{ErrorCode::InvalidState, QStringLiteral("GO : aucune cue n'est sous la tête de lecture.")};
    const CueId current = m_playhead;
    const auto location = m_project->locationOf(current);
    const auto& siblings = *m_project->childrenOf(location->parent);
    // La tête de lecture saute les cues que la chaîne de continuation va déclencher (R8).
    size_t last = static_cast<size_t>(location->index);
    for (const Cue* c = m_project->findCue(siblings[last]); c && c->enabled && c->continueMode != ContinueMode::DoNotContinue;) {
        size_t j = last + 1;
        while (j < siblings.size() && !m_project->findCue(siblings[j])->enabled)
            ++j;
        if (j >= siblings.size()) {
            last = siblings.size() - 1;
            break;
        }
        last = j;
        c = m_project->findCue(siblings[last]);
    }
    m_playhead = last + 1 < siblings.size() ? siblings[last + 1] : CueId();

    trigger(current, m_project, 0);
    pump();
    // Préparation de ce que lancera le GO suivant, après le déclenchement : le GO n'attend
    // jamais un chargement.
    prepareGoSet(m_playhead);
    return {};
}

void CueEngine::start(CueId cue)
{
    const OrderGroup group(*m_executors);
    pump();
    if (m_project)
        trigger(cue, m_project, 0);
    pump();
}

void CueEngine::stop(CueId cue)
{
    const OrderGroup group(*m_executors);
    pump();
    stopNow(cue);
    pump(); // interruption éventuelle des groupes parents (différée au même instant)
}

void CueEngine::stopNow(CueId cue)
{
    if (const auto it = m_byCue.find(cue); it != m_byCue.end())
        endRun(it->second, EngineEvent::Type::Stopped);
}

void CueEngine::stopAll()
{
    const OrderGroup group(*m_executors);
    pump();
    stopAllNow();
}

void CueEngine::panic(Duration fade)
{
    // Pas de pump() d'abord : rien de ce qui était dû ne doit encore partir.
    m_now = std::max(m_now, m_clock.now());
    const bool second = m_panicFadeEnd && m_now < *m_panicFadeEnd; // second appui : on coupe
    const Duration f = second || fade < Duration(0) ? Duration(0) : fade;
    m_executors->forEach([f](const ICueExecutor& e) { e.panic(f); }); // médias d'abord
    stopAllNow();
    m_scheduler.clear();
    m_panicFadeEnd = f > Duration(0) ? std::optional<ClockTime>(m_now + f) : std::nullopt;
    emitEvent(EngineEvent::Type::Panic, {},
              f > Duration(0) ? QStringLiteral("PANIC : toutes les cues sont arrêtées, le son baisse en %1 s ; un second "
                                               "PANIC coupe tout aussitôt.")
                                    .arg(QString::number(std::chrono::duration<double>(f).count(), 'f', 1))
              : second        ? QStringLiteral("PANIC : second appui, tout est coupé.")
                              : QStringLiteral("PANIC : toutes les cues sont arrêtées."));
}

void CueEngine::pause(CueId cue)
{
    const OrderGroup group(*m_executors);
    pump();
    if (const auto it = m_byCue.find(cue); it != m_byCue.end())
        setPaused(it->second, true);
}

void CueEngine::resume(CueId cue)
{
    const OrderGroup group(*m_executors);
    pump();
    if (const auto it = m_byCue.find(cue); it != m_byCue.end())
        setPaused(it->second, false);
    pump();
}

void CueEngine::pauseAll()
{
    const OrderGroup group(*m_executors);
    pump();
    std::vector<RunId> roots;
    for (const auto& [id, rec] : m_runs)
        if (rec->parent == 0)
            roots.push_back(id);
    for (RunId id : roots)
        setPaused(id, true);
}

void CueEngine::resumeAll()
{
    const OrderGroup group(*m_executors);
    pump();
    std::vector<RunId> roots;
    for (const auto& [id, rec] : m_runs)
        if (rec->parent == 0)
            roots.push_back(id);
    for (RunId id : roots)
        setPaused(id, false);
    pump();
}

void CueEngine::restart(CueId cue)
{
    const OrderGroup group(*m_executors);
    pump();
    stopNow(cue);
    pump(); // interruption éventuelle des parents, au même instant
    if (m_project)
        trigger(cue, m_project, 0);
    pump();
}

void CueEngine::setPaused(RunId id, bool paused)
{
    Record* rec = find(id);
    if (!rec || rec->paused == paused || rec->ending)
        return;
    std::vector<RunId> children;
    for (const auto& [childId, child] : m_runs)
        if (child->parent == id)
            children.push_back(childId);
    for (RunId c : children)
        setPaused(c, paused);
    rec = find(id);
    if (!rec)
        return;
    if (paused) {
        for (const auto& [t, task] : rec->tasks) {
            m_scheduler.cancel(t);
            rec->suspended.push_back({task.due - m_now, task.fn, t == rec->continueTask});
        }
        rec->tasks.clear();
        rec->paused = true;
        rec->stateBeforePause = rec->state;
        rec->state = CueRunState::Paused;
        if (rec->run)
            rec->run->pause();
        emitEvent(EngineEvent::Type::Paused, rec->cueRef.id());
    } else {
        rec->paused = false;
        rec->state = rec->stateBeforePause;
        std::vector<Record::SuspendedTask> tasks = std::exchange(rec->suspended, {});
        for (const auto& task : tasks) {
            const Scheduler::TaskId t = rec->scheduleShared(task.remaining, task.fn);
            if (task.isContinue)
                rec->continueTask = t;
        }
        if (rec->run)
            rec->run->resume();
        emitEvent(EngineEvent::Type::Resumed, rec->cueRef.id());
    }
}

void CueEngine::stopAllNow()
{
    std::vector<RunId> roots;
    for (const auto& [id, rec] : m_runs)
        if (rec->parent == 0)
            roots.push_back(id);
    for (RunId id : roots)
        endRun(id, EngineEvent::Type::Stopped);
}

void CueEngine::tick()
{
    const OrderGroup group(*m_executors); // enchaînements dus au même instant : ensemble
    pump();
}

void CueEngine::pump()
{
    const ClockTime now = m_clock.now();
    size_t executed = 0;
    while (auto due = m_scheduler.popDue(now)) {
        m_now = due->at;
        due->task();
        if (++executed >= kMaxTasksPerTick) {
            emitEvent(EngineEvent::Type::Error, {},
                      QStringLiteral("Trop d'opérations au même instant : arrêt général de sécurité."));
            stopAllNow();
            break;
        }
    }
    m_now = std::max(m_now, now);
}

bool CueEngine::trigger(CueId cueId, const std::shared_ptr<const Project>& project, RunId parent,
                        std::optional<MediaPoint> start)
{
    const Cue* cue = project->findCue(cueId);
    if (!cue) {
        emitEvent(EngineEvent::Type::Error, cueId, QStringLiteral("Cue introuvable : déclenchement impossible."));
        return false;
    }
    if (!cue->enabled) {
        emitEvent(EngineEvent::Type::Skipped, cueId,
                  QStringLiteral("La cue « %1 » est désactivée : non exécutée.").arg(cueLabel(*cue)));
        return false;
    }
    if (m_byCue.count(cueId)) {
        emitEvent(EngineEvent::Type::Ignored, cueId,
                  QStringLiteral("La cue « %1 » est déjà en cours : nouveau déclenchement ignoré.").arg(cueLabel(*cue)));
        return false;
    }
    for (const ValidationIssue& issue : validateCue(*project, *cue)) {
        if (issue.severity == IssueSeverity::Error) {
            emitEvent(EngineEvent::Type::Error, cueId, issue.message);
            return false;
        }
    }
    if (!m_executors->find(cue->type())) {
        emitEvent(EngineEvent::Type::Error, cueId,
                  QStringLiteral("Aucun moteur d'exécution pour le type « %1 ».").arg(cue->type()));
        return false;
    }
    if (m_depth >= kMaxTriggerDepth) {
        emitEvent(EngineEvent::Type::Error, cueId,
                  QStringLiteral("Chaîne de déclenchements trop longue (plus de %1 niveaux) : cue « %2 » non exécutée.")
                      .arg(kMaxTriggerDepth)
                      .arg(cueLabel(*cue)));
        return false;
    }

    // Continuation effective : celle de la cue, adaptée par la cue parente qui l'a lancée (R6, R7).
    ContinueMode continuation = cue->continueMode;
    Record* parentRecord = find(parent);
    if (parentRecord && parentRecord->run) {
        switch (parentRecord->run->childContinuation()) {
        case ChildContinuation::Own: break;
        case ChildContinuation::FollowByDefault:
            if (continuation == ContinueMode::DoNotContinue)
                continuation = ContinueMode::AutoFollow;
            break;
        case ChildContinuation::Ignore: continuation = ContinueMode::DoNotContinue; break;
        }
    }

    const RunId id = m_nextRun++;
    m_runs.emplace(id, std::make_unique<Record>(*this, id, parent, project, *cue));
    m_byCue.emplace(cueId, id);
    find(id)->continuation = continuation;
    find(id)->start = start;
    m_failures.erase(cueId); // relancée : l'ancienne position d'échec est oubliée
    if (parentRecord)
        ++parentRecord->children;
    if (cue->preWait > Duration(0)) {
        emitEvent(EngineEvent::Type::PreWaitStarted, cueId);
        find(id)->schedule(cue->preWait, [this, id] { beginAction(id); });
    } else {
        beginAction(id);
    }
    return true;
}

void CueEngine::beginAction(RunId id)
{
    Record* rec = find(id);
    if (!rec)
        return;
    rec->state = CueRunState::Running;
    emitEvent(EngineEvent::Type::Started, rec->cueRef.id());
    // Auto-Continue (R2) : la suivante part au début de l'action plus la post-attente. Programmé
    // avant l'action, pour qu'une post-attente nulle démarre la suivante au même instant.
    if (rec->continuation == ContinueMode::AutoContinue) {
        rec->continueTask = rec->schedule(rec->cueRef.postWait, [this, id] {
            Record* r = find(id);
            r->continued = true;
            const bool waitingOnlyForThis = r->state == CueRunState::PostWait;
            continueAfter(id);
            if (waitingOnlyForThis)
                removeRun(id, ChildOutcome::Finished, std::nullopt);
        });
    }
    rec->run = m_executors->find(rec->cueRef.type())->createRun(*rec);
    ++m_depth;
    rec->run->start();
    --m_depth;
}

void CueEngine::requestEnd(RunId id, EngineEvent::Type outcome)
{
    Record* rec = find(id);
    if (!rec || rec->finishing)
        return;
    rec->finishing = true;
    rec->schedule(Duration(0), [this, id, outcome] { endRun(id, outcome); });
}

void CueEngine::endRun(RunId id, EngineEvent::Type outcome)
{
    Record* rec = find(id);
    if (!rec || rec->ending)
        return;

    // Fin normale avec continuation (R2, R3, R5) : la cue reste active pendant sa post-attente.
    if (outcome == EngineEvent::Type::Finished && rec->state != CueRunState::PostWait) {
        const bool follow = rec->continuation == ContinueMode::AutoFollow;
        const bool continuePending = rec->continuation == ContinueMode::AutoContinue && !rec->continued;
        if (follow || continuePending) {
            stopChildren(id);
            // Les tâches de l'action sont annulées ; seule reste la tâche Auto-Continue en attente.
            std::optional<Record::PendingTask> keep;
            for (const auto& [t, task] : rec->tasks) {
                if (continuePending && t == rec->continueTask)
                    keep = task;
                else
                    m_scheduler.cancel(t);
            }
            rec->tasks.clear();
            if (continuePending && keep)
                rec->tasks.emplace(rec->continueTask, *keep);
            const CueId cue = rec->cueRef.id();
            emitEvent(EngineEvent::Type::Finished, cue);
            if (continuePending) {
                rec->state = CueRunState::PostWait; // la tâche Auto-Continue terminera la cue
                emitEvent(EngineEvent::Type::PostWaitStarted, cue);
                return;
            }
            if (rec->cueRef.postWait > Duration(0)) {
                rec->state = CueRunState::PostWait;
                emitEvent(EngineEvent::Type::PostWaitStarted, cue);
                rec->schedule(rec->cueRef.postWait, [this, id] {
                    continueAfter(id);
                    removeRun(id, ChildOutcome::Finished, std::nullopt);
                });
                return;
            }
            continueAfter(id);
            removeRun(id, ChildOutcome::Finished, std::nullopt);
            return;
        }
    }

    // Les enfants s'arrêtent d'abord ; le parent, en cours d'arrêt, n'est pas notifié.
    rec->ending = true;
    stopChildren(id);
    removeRun(id, outcome == EngineEvent::Type::Finished ? ChildOutcome::Finished : ChildOutcome::Stopped, outcome);
}

void CueEngine::stopChildren(RunId id)
{
    std::vector<RunId> children;
    for (const auto& [childId, child] : m_runs)
        if (child->parent == id)
            children.push_back(childId);
    for (RunId c : children)
        endRun(c, EngineEvent::Type::Stopped);
}

void CueEngine::cancelTasks(Record& rec)
{
    for (const auto& [t, task] : rec.tasks)
        m_scheduler.cancel(t);
    rec.tasks.clear();
    rec.suspended.clear();
}

void CueEngine::removeRun(RunId id, ChildOutcome outcome, std::optional<EngineEvent::Type> event)
{
    Record* rec = find(id);
    if (!rec)
        return;
    rec->ending = true;
    cancelTasks(*rec);
    const CueId cue = rec->cueRef.id();
    const RunId parent = rec->parent;
    const QString failure = rec->failure;
    if (event == EngineEvent::Type::Error && rec->failedAt)
        m_failures[cue] = *rec->failedAt;
    std::unique_ptr<Record> owned = std::move(m_runs.at(id));
    m_runs.erase(id);
    m_byCue.erase(cue);
    if (event)
        emitEvent(*event, cue, *event == EngineEvent::Type::Error ? failure : QString());

    if (Record* p = find(parent)) {
        --p->children;
        if (!p->ending && !p->finishing && p->run)
            p->run->onChildEnded(cue, outcome);
    }
}

void CueEngine::continueAfter(RunId id)
{
    // R1 : la sœur suivante, dans le même conteneur de la copie figée ; les sœurs qui ne
    // démarrent pas (désactivées, invalides, déjà en cours) sont sautées.
    Record* rec = find(id);
    if (!rec)
        return;
    if (rec->parent != 0) {
        const Record* p = find(rec->parent);
        if (!p || p->ending || p->finishing)
            return;
    }
    const std::shared_ptr<const Project> snapshot = rec->snapshot;
    const RunId parent = rec->parent;
    const auto location = snapshot->locationOf(rec->cueRef.id());
    if (!location)
        return;
    const auto& siblings = *snapshot->childrenOf(location->parent);
    for (size_t i = static_cast<size_t>(location->index) + 1; i < siblings.size(); ++i)
        if (trigger(siblings[i], snapshot, parent))
            return;
}

} // namespace cueba
