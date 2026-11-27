#include "SeekBar.h"

#include "Theme.h"
#include "core/ClockText.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

namespace cueba::ui {

SeekBar::SeekBar(QWidget* parent) : QWidget(parent), m_color(theme::kRunning)
{
    setObjectName(QStringLiteral("transportProgress"));
    setFixedHeight(14);
    setFocusPolicy(Qt::ClickFocus); // le focus pendant un glissement, pour Échap
    setMouseTracking(false);
}

void SeekBar::setFraction(double fraction)
{
    if (fraction == m_fraction)
        return;
    m_fraction = fraction;
    update();
}

void SeekBar::setColor(unsigned rgb)
{
    if (rgb == m_color)
        return;
    m_color = rgb;
    update();
}

void SeekBar::setSeekLength(std::optional<Duration> length)
{
    if (length && length->count() <= 0)
        length.reset();
    m_length = length;
    if (!m_length && m_dragging)
        cancel(); // la cible ne joue plus : le glissement en cours n'aboutit à rien
    setCursor(isSeekable() ? Qt::PointingHandCursor : Qt::ArrowCursor);
    setToolTip(isSeekable() ? QStringLiteral("Cliquer ou glisser pour se déplacer dans la passe en cours (au relâchement ; "
                                             "Échap pendant le glissement : annulé)")
                            : QString());
}

void SeekBar::setLocked(bool locked)
{
    m_locked = locked;
    if (locked && m_dragging)
        cancel();
    setSeekLength(m_length);
}

Duration SeekBar::positionAt(int x) const
{
    if (!m_length || width() <= 0)
        return Duration(0);
    const double f = std::clamp(double(x) / double(width()), 0.0, 1.0);
    // Une position à la Fin exacte est refusée par le moteur : la dernière trame visée reste dedans.
    const auto us = static_cast<std::int64_t>(f * double(m_length->count()));
    return Duration(std::min<std::int64_t>(us, m_length->count() - 1000));
}

void SeekBar::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const QRect r = rect().adjusted(0, 2, 0, -2);
    p.fillRect(r, QColor(0x24, 0x26, 0x2c));
    if (m_fraction >= 0) {
        QRect done = r;
        done.setWidth(int(std::clamp(m_fraction, 0.0, 1.0) * r.width()));
        p.fillRect(done, isEnabled() ? QColor(m_color) : QColor(theme::kMuted));
    }
    if (m_dragging) { // repère du temps visé
        p.fillRect(QRect(std::clamp(m_dragX, 0, width() - 2), 0, 2, height()), QColor(0xff, 0xff, 0xff));
    }
    if (m_locked && m_length) {
        p.setPen(QColor(theme::kMuted));
        p.drawRect(r.adjusted(0, 0, -1, -1));
    }
}

void SeekBar::showTip(const QPoint& global)
{
    QToolTip::showText(global, QStringLiteral("Aller à %1").arg(formatClock(positionAt(m_dragX))), this);
}

void SeekBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !isSeekable()) {
        if (event->button() == Qt::LeftButton && m_locked && m_length && isEnabled())
            emit lockedClick();
        QWidget::mousePressEvent(event);
        return;
    }
    m_dragging = true;
    m_dragX = int(event->position().x());
    emit seekStarted();
    setFocus(Qt::MouseFocusReason);
    showTip(event->globalPosition().toPoint());
    update();
}

void SeekBar::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_dragging)
        return;
    m_dragX = int(event->position().x());
    showTip(event->globalPosition().toPoint());
    update();
}

void SeekBar::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_dragging || event->button() != Qt::LeftButton)
        return;
    m_dragging = false;
    m_dragX = int(event->position().x());
    QToolTip::hideText();
    update();
    if (isSeekable())
        emit seekRequested(positionAt(m_dragX));
}

void SeekBar::cancel()
{
    m_dragging = false;
    QToolTip::hideText();
    update();
    emit seekCancelled();
}

bool SeekBar::event(QEvent* event)
{
    // Pendant un glissement, Échap est pour la barre (annuler), jamais pour « Tout arrêter ».
    if (event->type() == QEvent::ShortcutOverride && m_dragging && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    return QWidget::event(event);
}

void SeekBar::keyPressEvent(QKeyEvent* event)
{
    if (m_dragging && event->key() == Qt::Key_Escape) {
        cancel();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace cueba::ui
