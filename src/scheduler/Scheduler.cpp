#include "scheduler/Scheduler.h"

namespace cueba {

Scheduler::TaskId Scheduler::schedule(ClockTime at, Task task)
{
    const TaskId id = m_next++;
    m_tasks.emplace(Key{at, id}, std::move(task));
    m_times.emplace(id, at);
    return id;
}

bool Scheduler::cancel(TaskId id)
{
    const auto it = m_times.find(id);
    if (it == m_times.end())
        return false;
    m_tasks.erase(Key{it->second, id});
    m_times.erase(it);
    return true;
}

std::optional<Scheduler::DueTask> Scheduler::popDue(ClockTime now)
{
    if (m_tasks.empty() || m_tasks.begin()->first.at > now)
        return std::nullopt;
    auto node = m_tasks.extract(m_tasks.begin());
    m_times.erase(node.key().id);
    return DueTask{node.key().at, std::move(node.mapped())};
}

std::optional<ClockTime> Scheduler::nextDue() const
{
    if (m_tasks.empty())
        return std::nullopt;
    return m_tasks.begin()->first.at;
}

} // namespace cueba
