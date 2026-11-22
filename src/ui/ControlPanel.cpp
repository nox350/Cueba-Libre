#include "ControlPanel.h"

#include "Theme.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QResizeEvent>
#include <QToolButton>
#include <QVBoxLayout>

namespace cueba::ui {

namespace {

QToolButton* bigButton(QAction* action, const QString& objectName, unsigned color, int width, QWidget* parent)
{
    auto* b = new QToolButton(parent);
    b->setObjectName(objectName);
    b->setDefaultAction(action);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly);
    b->setMinimumSize(width, 56);
    b->setStyleSheet(QStringLiteral("QToolButton { font-size: 16px; font-weight: bold; border-radius: 6px; "
                                    "border: 2px solid #%1; background: #%2; color: white; padding: 4px 10px; }"
                                    "QToolButton:disabled { border-color: #3a3d45; background: #24262c; color: #6b707a; }"
                                    "QToolButton:pressed { background: #%1; }")
                         .arg(color, 6, 16, QLatin1Char('0'))
                         .arg(QColor(color).darker(220).rgb() & 0xffffff, 6, 16, QLatin1Char('0')));
    return b;
}

} // namespace

ControlPanel::ControlPanel(const Actions& actions, QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("controlPanel"));
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(bigButton(actions.go, QStringLiteral("goButton"), theme::kAccent, 140, this));
    buttons->addWidget(bigButton(actions.stop, QStringLiteral("stopButton"), theme::kMuted, 90, this));
    buttons->addWidget(bigButton(actions.stopAll, QStringLiteral("stopAllButton"), theme::kWaiting, 110, this));
    buttons->addWidget(bigButton(actions.panic, QStringLiteral("panicButton"), theme::kShow, 110, this));
    buttons->addSpacing(16);
    buttons->addWidget(bigButton(actions.previous, QStringLiteral("previousButton"), theme::kMuted, 90, this));
    buttons->addWidget(bigButton(actions.next, QStringLiteral("nextButton"), theme::kMuted, 90, this));
    buttons->addStretch(1);

    m_next = new QLabel(this);
    m_next->setObjectName(QStringLiteral("nextCueLabel"));
    m_next->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: bold;"));
    m_running = new QLabel(this);
    m_running->setObjectName(QStringLiteral("runningLabel"));
    m_error = new QLabel(this);
    m_error->setObjectName(QStringLiteral("lastErrorLabel"));
    m_error->setStyleSheet(QStringLiteral("color: #%1;").arg(theme::kFailure, 6, 16, QLatin1Char('0')));
    // Une seule ligne, tronquée par « … » : un message long ne déborde jamais sur les boutons
    // (constaté en P3-1). Le texte complet est dans l'infobulle et dans le journal.
    m_error->setWordWrap(false);
    m_error->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* info = new QHBoxLayout;
    info->addWidget(m_next, 2);
    info->addWidget(m_running, 1);
    info->addWidget(m_error, 3);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addLayout(info);
    setNextCue({});
    setRunningCount(0);
    setLastError({});
}

void ControlPanel::setNextCue(const QString& text)
{
    m_next->setText(text.isEmpty() ? QStringLiteral("Prochaine : aucune") : QStringLiteral("Prochaine : %1").arg(text));
}

void ControlPanel::setRunningCount(int count)
{
    m_running->setText(count == 0 ? QStringLiteral("Aucune cue en cours")
                                  : count == 1 ? QStringLiteral("1 cue en cours")
                                               : QStringLiteral("%1 cues en cours").arg(count));
}

void ControlPanel::setLastError(const QString& message)
{
    m_errorText = message.isEmpty() ? QString() : QStringLiteral("Dernière erreur : %1").arg(message);
    m_error->setToolTip(m_errorText);
    updateErrorText();
}

void ControlPanel::updateErrorText()
{
    m_error->setText(m_error->fontMetrics().elidedText(m_errorText, Qt::ElideRight, std::max(m_error->width(), 40)));
}

void ControlPanel::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateErrorText();
}

} // namespace cueba::ui
