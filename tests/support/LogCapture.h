#pragma once

// Capture des messages Qt (catégorie et texte) pendant la durée de vie de l'objet. Thread-safe :
// le moteur audio journalise depuis son thread de contrôle.

#include <QMessageLogContext>
#include <QString>
#include <QStringList>

#include <mutex>

namespace cueba::test {

class LogCapture {
public:
    LogCapture()
    {
        instance() = this;
        m_previous = qInstallMessageHandler(&LogCapture::handler);
    }
    ~LogCapture()
    {
        qInstallMessageHandler(m_previous);
        instance() = nullptr;
    }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    // Lignes « catégorie: message ».
    QStringList lines() const
    {
        std::lock_guard lock(m_mutex);
        return m_lines;
    }
    bool contains(const QString& category, const QString& text) const
    {
        for (const QString& line : lines())
            if (line.startsWith(category + QStringLiteral(": ")) && line.contains(text))
                return true;
        return false;
    }

private:
    static LogCapture*& instance()
    {
        static LogCapture* current = nullptr;
        return current;
    }
    static void handler(QtMsgType type, const QMessageLogContext& context, const QString& message)
    {
        if (LogCapture* self = instance()) {
            {
                std::lock_guard lock(self->m_mutex);
                self->m_lines << QStringLiteral("%1: %2").arg(QLatin1String(context.category ? context.category : "default"), message);
            }
            if (self->m_previous)
                self->m_previous(type, context, message);
        }
    }

    QtMessageHandler m_previous = nullptr;
    mutable std::mutex m_mutex;
    QStringList m_lines;
};

} // namespace cueba::test
