#include "platform/SleepInhibitor.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QObject>

#include <optional>

namespace cueba {

namespace {

class LogindSleepInhibitor final : public ISleepInhibitor {
public:
    ~LogindSleepInhibitor() override { release(); }

    void acquire(const QString& reason, std::function<void(Result<void>)> done) override
    {
        release();
        const quint64 request = ++m_request;
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"),
                                                           QStringLiteral("/org/freedesktop/login1"),
                                                           QStringLiteral("org.freedesktop.login1.Manager"),
                                                           QStringLiteral("Inhibit"));
        call << QStringLiteral("sleep:idle") << QStringLiteral("Cueba - Libre") << reason << QStringLiteral("block");
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected()) {
            done(Error{ErrorCode::IoError, QStringLiteral("bus système D-Bus inaccessible.")});
            return;
        }
        // Enfant de m_context : détruit avec l'objet, la réponse ne rappelle jamais un objet détruit.
        auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 5000), &m_context);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, &m_context,
                         [this, request, done = std::move(done)](QDBusPendingCallWatcher* w) {
                             w->deleteLater();
                             QDBusPendingReply<QDBusUnixFileDescriptor> reply = *w;
                             if (request != m_request)
                                 return; // relâché ou redemandé entre-temps : le descripteur se ferme ici
                             if (reply.isError()) {
                                 done(Error{ErrorCode::IoError, reply.error().message()});
                                 return;
                             }
                             m_lock = reply.value();
                             done({});
                         });
    }

    void release() override
    {
        ++m_request;   // une réponse encore attendue sera ignorée
        m_lock.reset(); // fermer le descripteur relâche le verrou
    }

    bool isActive() const override { return m_lock && m_lock->isValid(); }

private:
    QObject m_context;
    quint64 m_request = 0;
    std::optional<QDBusUnixFileDescriptor> m_lock;
};

} // namespace

std::unique_ptr<ISleepInhibitor> createLogindSleepInhibitor() { return std::make_unique<LogindSleepInhibitor>(); }
std::unique_ptr<ISleepInhibitor> createSystemSleepInhibitor() { return createLogindSleepInhibitor(); }

} // namespace cueba
