#pragma once

#include "core/Clock.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>

namespace cueba {

// File de tâches datées sur l'horloge du moteur. Ordre d'exécution : instant prévu, puis
// ordre d'insertion. Pas de thread : le propriétaire appelle popDue() quand il le souhaite.
class Scheduler {
public:
    using TaskId = std::uint64_t;
    using Task = std::function<void()>;

    struct DueTask {
        ClockTime at; // instant prévu (et non instant réel d'exécution)
        Task task;
    };

    TaskId schedule(ClockTime at, Task task);
    bool cancel(TaskId id);
    // Retire et renvoie la prochaine tâche due à « now », s'il y en a une.
    std::optional<DueTask> popDue(ClockTime now);
    std::optional<ClockTime> nextDue() const;
    size_t pending() const { return m_tasks.size(); }
    // Retire toutes les tâches (PANIC).
    void clear()
    {
        m_tasks.clear();
        m_times.clear();
    }

private:
    struct Key {
        ClockTime at;
        TaskId id;
        friend bool operator<(const Key& a, const Key& b) { return a.at != b.at ? a.at < b.at : a.id < b.id; }
    };
    std::map<Key, Task> m_tasks;
    std::unordered_map<TaskId, ClockTime> m_times;
    TaskId m_next = 1;
};

} // namespace cueba
