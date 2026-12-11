#include "core/ThreadPriority.h"

#include <QtGlobal>

#if defined(Q_OS_LINUX)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <pthread.h>
#include <pthread/qos.h>
#endif

namespace cueba {

void lowerCurrentThreadPriority(DiskPriority disk)
{
#if defined(Q_OS_LINUX)
    // Processeur : sous Linux, setpriority vise le fil quand on lui donne son identifiant.
    (void)setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);
    if (disk == DiskPriority::Low) {
        constexpr int kWhoProcess = 1, kClassBestEffort = 2, kClassShift = 13;
        (void)syscall(SYS_ioprio_set, kWhoProcess, static_cast<int>(gettid()), (kClassBestEffort << kClassShift) | 7);
    }
#elif defined(Q_OS_WIN)
    if (disk == DiskPriority::Low)
        (void)SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    else
        (void)SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(Q_OS_MACOS)
    Q_UNUSED(disk); // la classe « utility » ralentit déjà le disque avec le processeur
    (void)pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#else
    Q_UNUSED(disk);
#endif
}

} // namespace cueba
