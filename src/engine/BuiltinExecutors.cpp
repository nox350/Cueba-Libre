#include "engine/CueExecutor.h"

#include "engine/AudioExecutor.h"

#include "model/BuiltinCueTypes.h"

namespace cueba {

bool ExecutorRegistry::add(const CueTypeId& type, std::unique_ptr<ICueExecutor> executor)
{
    if (!executor || m_executors.count(type))
        return false;
    m_executors.emplace(type, std::move(executor));
    return true;
}

const ICueExecutor* ExecutorRegistry::find(const CueTypeId& type) const
{
    const auto it = m_executors.find(type);
    return it == m_executors.end() ? nullptr : it->second.get();
}

namespace {

class MemoRun final : public ICueRun {
public:
    explicit MemoRun(RunContext& c) : m_c(c) {}
    void start() override { m_c.finish(); }

private:
    RunContext& m_c;
};

class WaitRun final : public ICueRun {
public:
    explicit WaitRun(RunContext& c) : m_c(c) {}
    void start() override
    {
        const Duration d = m_c.cue().paramsAs<WaitParams>()->duration;
        if (d <= Duration(0))
            m_c.finish();
        else
            m_c.schedule(d, [this] { m_c.finish(); });
    }

private:
    RunContext& m_c;
};

class StartRun final : public ICueRun {
public:
    explicit StartRun(RunContext& c) : m_c(c) {}
    void start() override
    {
        for (const CueId& target : m_c.cue().targets)
            m_c.trigger(target);
        m_c.finish();
    }

private:
    RunContext& m_c;
};

class StopRun final : public ICueRun {
public:
    explicit StopRun(RunContext& c) : m_c(c) {}
    void start() override
    {
        for (const CueId& target : m_c.cue().targets)
            m_c.stop(target);
        m_c.finish();
    }

private:
    RunContext& m_c;
};

// Groupe : séquentiel ou parallèle, avec boucles (1 passage, n passages, ou infini = 0).
// - Séquentiel : le groupe démarre son premier enfant ; la suite est la continuation gérée par le
//   moteur, avec un Auto-Follow implicite pour les enfants sans continuation (R6). Le passage se
//   termine quand plus aucun enfant n'est actif (post-attentes comprises).
// - Parallèle : tous les enfants au même instant ; leur continuation est ignorée (R7).
// Un passage de durée nulle n'est pas répété. Enfant arrêté de l'extérieur : en séquentiel, le
// groupe passe aussitôt à l'état arrêté ; en parallèle, les autres enfants continuent, puis le
// groupe se termine à l'état arrêté (pas de passage de boucle suivant).
class GroupRun final : public ICueRun {
public:
    explicit GroupRun(RunContext& c) : m_c(c), m_params(*c.cue().paramsAs<GroupParams>()) {}

    void start() override
    {
        m_iterationStart = m_c.now();
        beginIteration();
    }

    ChildContinuation childContinuation() const override
    {
        return m_params.mode == GroupMode::Sequential ? ChildContinuation::FollowByDefault : ChildContinuation::Ignore;
    }

    void onChildEnded(CueId, ChildOutcome outcome) override
    {
        if (outcome == ChildOutcome::Stopped) {
            if (m_params.mode == GroupMode::Sequential) {
                m_c.interrupt();
                return;
            }
            m_interrupted = true;
        }
        if (m_c.activeChildren() > 0)
            return;
        if (m_interrupted)
            m_c.interrupt();
        else
            endIteration();
    }

private:
    void beginIteration()
    {
        m_interrupted = false;
        bool started = false;
        for (const CueId& child : m_c.cue().children()) {
            started = m_c.startChild(child) || started;
            if (started && m_params.mode == GroupMode::Sequential)
                return; // la suite vient de la continuation
        }
        if (!started)
            endIteration();
    }

    void endIteration()
    {
        ++m_iteration;
        const bool again = m_params.loop.isInfinite() || m_iteration < m_params.loop.count;
        if (!again) {
            m_c.finish();
            return;
        }
        if (m_c.now() == m_iterationStart) {
            m_c.warn(QStringLiteral("Le groupe « %1 » boucle sans aucune durée : boucle interrompue pour éviter un "
                                    "blocage.")
                         .arg(cueLabel(m_c.cue())));
            m_c.finish();
            return;
        }
        m_iterationStart = m_c.now();
        beginIteration();
    }

    RunContext& m_c;
    GroupParams m_params;
    ClockTime m_iterationStart{};
    int m_iteration = 0;
    bool m_interrupted = false;
};

template <typename Run>
class SimpleExecutor final : public ICueExecutor {
public:
    std::unique_ptr<ICueRun> createRun(RunContext& c) const override { return std::make_unique<Run>(c); }
};

} // namespace

void registerBuiltinExecutors(ExecutorRegistry& r, std::shared_ptr<IAudioEngine> audio)
{
    r.add(cuetype::Audio, std::make_unique<AudioExecutor>(std::move(audio)));
    r.add(cuetype::Memo, std::make_unique<SimpleExecutor<MemoRun>>());
    r.add(cuetype::Wait, std::make_unique<SimpleExecutor<WaitRun>>());
    r.add(cuetype::Group, std::make_unique<SimpleExecutor<GroupRun>>());
    r.add(cuetype::Start, std::make_unique<SimpleExecutor<StartRun>>());
    r.add(cuetype::Stop, std::make_unique<SimpleExecutor<StopRun>>());
}

std::shared_ptr<ExecutorRegistry> createBuiltinExecutorRegistry(std::shared_ptr<IAudioEngine> audio)
{
    auto r = std::make_shared<ExecutorRegistry>();
    registerBuiltinExecutors(*r, std::move(audio));
    return r;
}

} // namespace cueba
