#include "platform/SleepInhibitor.h"

#include <QMetaObject>
#include <QObject>

#include <windows.h>

namespace cueba {

namespace {

// SetThreadExecutionState vaut pour le fil appelant : acquire() et release() sont appelés depuis
// le fil de l'interface (boucle Qt), qui vit aussi longtemps que l'application.
class WindowsSleepInhibitor final : public ISleepInhibitor {
public:
    ~WindowsSleepInhibitor() override { release(); }

    void acquire(const QString& reason, std::function<void(Result<void>)> done) override
    {
        Q_UNUSED(reason); // Windows ne garde pas de motif pour cette demande
        release();
        const quint64 request = ++m_request;
        const bool granted = SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) != 0;
        m_active = granted;
        // Même contrat que les autres systèmes : la réponse arrive plus tard, par la boucle Qt.
        QMetaObject::invokeMethod(
            &m_context,
            [this, request, granted, done = std::move(done)] {
                if (request != m_request)
                    return; // relâché ou redemandé entre-temps
                if (granted)
                    done({});
                else
                    done(Error{ErrorCode::IoError, QStringLiteral("Windows a refusé de bloquer la mise en veille.")});
            },
            Qt::QueuedConnection);
    }

    void release() override
    {
        ++m_request;
        if (m_active) {
            (void)SetThreadExecutionState(ES_CONTINUOUS);
            m_active = false;
        }
    }

    bool isActive() const override { return m_active; }

private:
    QObject m_context;
    quint64 m_request = 0;
    bool m_active = false;
};

} // namespace

std::unique_ptr<ISleepInhibitor> createSystemSleepInhibitor() { return std::make_unique<WindowsSleepInhibitor>(); }

} // namespace cueba
