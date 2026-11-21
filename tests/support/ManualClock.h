#pragma once

#include "core/Clock.h"

namespace cueba::test {

// Horloge pilotée par le test. N'existe que dans les tests, jamais dans l'application.
class ManualClock final : public IClock {
public:
    ClockTime now() const override { return m_now; }
    void advance(Duration d) { m_now += d; }
    void set(ClockTime t) { m_now = t; }

private:
    ClockTime m_now{};
};

} // namespace cueba::test
