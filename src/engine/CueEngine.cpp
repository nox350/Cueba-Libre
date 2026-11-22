#include "engine/CueEngine.h"

#include "model/Validation.h"

#include <unordered_set>

namespace cueba {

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
        const RunId self = id;
        CueEngine& e = engine;
        auto holder = std::make_shared<TaskId>(0);
        const TaskId t = e.m_scheduler.schedule(e.m_now + delay, [&e, self, holder, task = std::move(task)] {
            if (Record* r = e.find(self)) {
                r->tasks.erase(*holder);
                task();
            }
        });
        *holder = t;
        tasks.insert(t);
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
    void trigger(CueId target) override { engine.trigger(target, snapshot, 0); }
    void stop(CueId target) override
    {
        CueEngine& e = engine;
        e.m_scheduler.schedule(e.m_now, [&e, target] { e.stopNow(target); });
    }
    void warn(const QString& message) override { engine.emitEvent(EngineEvent::Type::Warning, cueRef.id(), message); }

    CueEngine& engine;
    const RunId id;
    const RunId parent;
    const std::shared_ptr<const Project> snapshot;
    const Cue& cueRef; // dans snapshot, donc stable
    CueRunState state = CueRunState::PreWait;
    std::unique_ptr<ICueRun> run;
    std::unordered_set<TaskId> tasks;
    bool finishing = false;
    bool ending = false;
};

CueEngine::CueEngine(const IClock& clock, std::shared_ptr<const ExecutorRegistry> executors)
    : m_clock(clock), m_executors(std::move(executors))
{
}

CueEngine::~CueEngine() = default;

void CueEngine::setProject(std::shared_ptr<const Project> project) { m_project = std::move(project); }
void CueEngine::setEventHandler(std::function<void(const EngineEvent&)> handler) { m_handler = std::move(handler); }
void CueEngine::setPlayhead(CueId cue) { m_playhead = cue; }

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
    pump(); // ce qui était dû avant ce GO passe d'abord
    if (!m_project || m_playhead.isNull() || !m_project->findCue(m_playhead))
        return Error{ErrorCode::InvalidState, QStringLiteral("GO : aucune cue n'est sous la tête de lecture.")};
    const CueId current = m_playhead;
    const auto location = m_project->locationOf(current);
    const auto* siblings = m_project->childrenOf(location->parent);
    const size_t next = static_cast<size_t>(location->index) + 1;
    m_playhead = next < siblings->size() ? (*siblings)[next] : CueId();

    trigger(current, m_project, 0);
    pump();
    return {};
}

void CueEngine::start(CueId cue)
{
    pump();
    if (m_project)
        trigger(cue, m_project, 0);
    pump();
}

void CueEngine::stop(CueId cue)
{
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
    pump();
    stopAllNow();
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

void CueEngine::tick() { pump(); }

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

bool CueEngine::trigger(CueId cueId, const std::shared_ptr<const Project>& project, RunId parent)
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

    const RunId id = m_nextRun++;
    m_runs.emplace(id, std::make_unique<Record>(*this, id, parent, project, *cue));
    m_byCue.emplace(cueId, id);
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
    rec->ending = true;

    // Les enfants s'arrêtent d'abord ; le parent, en cours d'arrêt, n'est pas notifié.
    std::vector<RunId> children;
    for (const auto& [childId, child] : m_runs)
        if (child->parent == id)
            children.push_back(childId);
    for (RunId c : children)
        endRun(c, EngineEvent::Type::Stopped);

    for (Scheduler::TaskId t : rec->tasks)
        m_scheduler.cancel(t);

    const CueId cue = rec->cueRef.id();
    const RunId parent = rec->parent;
    std::unique_ptr<Record> owned = std::move(m_runs.at(id));
    m_runs.erase(id);
    m_byCue.erase(cue);
    emitEvent(outcome, cue);

    if (Record* p = find(parent); p && !p->ending && !p->finishing && p->run)
        p->run->onChildEnded(cue, outcome == EngineEvent::Type::Finished ? ChildOutcome::Finished
                                                                         : ChildOutcome::Stopped);
}

} // namespace cueba
