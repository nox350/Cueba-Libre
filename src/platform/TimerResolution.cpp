#include "platform/TimerResolution.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <windows.h>
#include <timeapi.h>
#endif

namespace cueba {

TimerResolution::TimerResolution()
{
#ifdef Q_OS_WIN
    m_granted = timeBeginPeriod(1) == TIMERR_NOERROR;
    // Windows 11 : ne pas ignorer cette demande quand la fenêtre est réduite ou masquée.
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    state.StateMask = 0;
    (void)SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof state);
#else
    m_granted = true;
#endif
}

TimerResolution::~TimerResolution()
{
#ifdef Q_OS_WIN
    if (m_granted)
        timeEndPeriod(1);
#endif
}

} // namespace cueba
