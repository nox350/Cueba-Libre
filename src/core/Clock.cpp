#include "core/Clock.h"

namespace cueba {

SteadyClock::SteadyClock() : m_origin(std::chrono::steady_clock::now()) {}

ClockTime SteadyClock::now() const
{
    const auto elapsed = std::chrono::steady_clock::now() - m_origin;
    return ClockTime(std::chrono::duration_cast<Duration>(elapsed));
}

} // namespace cueba
