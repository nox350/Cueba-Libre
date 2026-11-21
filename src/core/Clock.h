#pragma once

#include <chrono>
#include <cstdint>

namespace cueba {

// Durées internes : microsecondes entières (aucune accumulation d'erreurs flottantes).
using Duration = std::chrono::microseconds;

// Horloge logique du moteur : temps monotone, origine propre à chaque IClock.
struct EngineClock {
    using rep = std::int64_t;
    using period = std::micro;
    using duration = std::chrono::microseconds;
    using time_point = std::chrono::time_point<EngineClock>;
    static constexpr bool is_steady = true;
};
using ClockTime = EngineClock::time_point;

class IClock {
public:
    virtual ~IClock() = default;
    virtual ClockTime now() const = 0;
};

// Horloge réelle monotone (std::chrono::steady_clock), origine à la construction.
class SteadyClock final : public IClock {
public:
    SteadyClock();
    ClockTime now() const override;

private:
    std::chrono::steady_clock::time_point m_origin;
};

} // namespace cueba
