#include "platform/SleepInhibitor.h"

#include <QMetaObject>
#include <QObject>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>

namespace cueba {

namespace {

class MacSleepInhibitor final : public ISleepInhibitor {
public:
    ~MacSleepInhibitor() override { release(); }

    void acquire(const QString& reason, std::function<void(Result<void>)> done) override
    {
        release();
        const quint64 request = ++m_request;
        const CFStringRef name = reason.toCFString();
        IOPMAssertionID id = kIOPMNullAssertionID;
        const IOReturn result =
            IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleDisplaySleep, kIOPMAssertionLevelOn, name, &id);
        CFRelease(name);
        if (result == kIOReturnSuccess)
            m_assertion = id;
        // Même contrat que les autres systèmes : la réponse arrive plus tard, par la boucle Qt.
        QMetaObject::invokeMethod(
            &m_context,
            [this, request, result, done = std::move(done)] {
                if (request != m_request)
                    return; // relâché ou redemandé entre-temps
                if (result == kIOReturnSuccess)
                    done({});
                else
                    done(Error{ErrorCode::IoError,
                               QStringLiteral("macOS a refusé de bloquer la mise en veille (code %1).").arg(result)});
            },
            Qt::QueuedConnection);
    }

    void release() override
    {
        ++m_request;
        if (m_assertion != kIOPMNullAssertionID) {
            (void)IOPMAssertionRelease(m_assertion);
            m_assertion = kIOPMNullAssertionID;
        }
    }

    bool isActive() const override { return m_assertion != kIOPMNullAssertionID; }

private:
    QObject m_context;
    quint64 m_request = 0;
    IOPMAssertionID m_assertion = kIOPMNullAssertionID;
};

} // namespace

std::unique_ptr<ISleepInhibitor> createSystemSleepInhibitor() { return std::make_unique<MacSleepInhibitor>(); }

} // namespace cueba
