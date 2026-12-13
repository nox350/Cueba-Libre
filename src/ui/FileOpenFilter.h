#pragma once

#include "log/Log.h"

#include <QEvent>
#include <QFileOpenEvent>
#include <QObject>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <utility>

namespace cueba::ui {

// macOS : un fichier ouvert depuis le Finder arrive par un événement, pas par les arguments
// (application déjà lancée, ou lancée par ce double-clic). Le filtre est posé dès la création de
// l'application, car l'événement peut arriver avant que la fenêtre existe (K43) : les fichiers
// reçus avant setHandler() sont gardés, puis remis dans l'ordre.
class FileOpenFilter : public QObject {
public:
    void setHandler(std::function<void(const QString&)> open)
    {
        m_open = std::move(open);
        for (const QString& file : std::exchange(m_waiting, {}))
            m_open(file);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() != QEvent::FileOpen)
            return QObject::eventFilter(watched, event);
        const auto* open = static_cast<QFileOpenEvent*>(event);
        const QString file = open->file().isEmpty() ? open->url().toLocalFile() : open->file();
        qCInfo(lcUi).noquote() << "Ouverture demandée par le système :" << (file.isEmpty() ? open->url().toString() : file)
                               << (m_open ? QString() : QStringLiteral("(gardée jusqu'à l'ouverture de la fenêtre)"));
        if (file.isEmpty())
            return true;
        if (m_open)
            m_open(file);
        else
            m_waiting.append(file);
        return true;
    }

private:
    std::function<void(const QString&)> m_open;
    QStringList m_waiting;
};

} // namespace cueba::ui
