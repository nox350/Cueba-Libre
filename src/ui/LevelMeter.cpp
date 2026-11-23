#include "LevelMeter.h"

#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace cueba::ui {

double PeakMeter::toDb(float linearPeak)
{
    if (!(linearPeak > 0.0f))
        return kFloorDb;
    return std::max(20.0 * std::log10(double(linearPeak)), kFloorDb);
}

void PeakMeter::feed(float peak, std::uint64_t clips, double dt)
{
    const double db = toDb(peak);
    MeterReading& r = m_reading;
    // Montée instantanée, retombée réglée.
    r.levelDb = db >= r.levelDb ? db : std::max(db, r.levelDb - kFallDbPerSecond * dt);
    // Crête maintenue kHoldSeconds, puis elle retombe, jamais sous le niveau.
    if (db >= r.holdDb) {
        r.holdDb = db;
        m_holdAge = 0.0;
    } else {
        m_holdAge += dt;
        if (m_holdAge > kHoldSeconds)
            r.holdDb = std::max(r.levelDb, r.holdDb - kFallDbPerSecond * dt);
    }
    // Écrêtage : hausse du compteur (rien n'est manqué entre deux relevés), ou crête au-delà de 0.
    if (clips > m_lastClips || peak > 1.0f)
        r.clipped = true;
    m_lastClips = clips;
}

namespace {
constexpr int kLed = 8; // taille du témoin d'écrêtage

double fraction(double db) { return std::clamp((db - PeakMeter::kFloorDb) / -PeakMeter::kFloorDb, 0.0, 1.0); }

QColor zoneColor(double db)
{
    if (db > -6.0)
        return QColor(0xd9, 0x3f, 0x3f); // rouge : près de 0 dBFS
    if (db > -18.0)
        return QColor(0xe6, 0xa0, 0x14); // orange
    return QColor(theme::kRunning);      // vert
}
} // namespace

LevelMeter::LevelMeter(Qt::Orientation orientation, QWidget* parent) : QWidget(parent), m_orientation(orientation)
{
    setToolTip(QStringLiteral("Crête en dBFS (−60 à 0). Témoin rouge : écrêtage, allumé jusqu'à sa réinitialisation "
                              "(clic sur le témoin, ou Exécution › Réinitialiser les crêtes)."));
}

void LevelMeter::setReading(const std::optional<MeterReading>& reading)
{
    if (reading == m_reading)
        return;
    m_reading = reading;
    update();
}

QSize LevelMeter::sizeHint() const { return m_orientation == Qt::Vertical ? QSize(12, 70) : QSize(120, 12); }

void LevelMeter::paintMeter(QPainter& p, const QRect& rect, Qt::Orientation orientation, const std::optional<MeterReading>& reading)
{
    const bool vertical = orientation == Qt::Vertical;
    // Témoin d'écrêtage : en haut (vertical) ou à droite (horizontal).
    const QRect led = vertical ? QRect(rect.left(), rect.top(), rect.width(), kLed)
                               : QRect(rect.right() - kLed + 1, rect.top(), kLed, rect.height());
    const QRect bar = vertical ? rect.adjusted(0, kLed + 2, 0, 0) : rect.adjusted(0, 0, -(kLed + 2), 0);
    p.fillRect(bar, QColor(0x24, 0x26, 0x2c));
    p.fillRect(led, reading && reading->clipped ? QColor(0xff, 0x30, 0x30) : QColor(0x3a, 0x3d, 0x45));
    if (!reading)
        return;
    // Barre en trois zones de couleur, jusqu'au niveau.
    const double f = fraction(reading->levelDb);
    for (double db : {-18.0, -6.0, 0.0}) {
        const double lo = db == -18.0 ? PeakMeter::kFloorDb : (db == -6.0 ? -18.0 : -6.0);
        const double a = fraction(lo), b = std::min(fraction(db), f);
        if (b <= a)
            continue;
        QRect zone = bar;
        if (vertical) {
            zone.setTop(bar.bottom() - int(bar.height() * b) + 1);
            zone.setBottom(bar.bottom() - int(bar.height() * a));
        } else {
            zone.setLeft(bar.left() + int(bar.width() * a));
            zone.setRight(bar.left() + int(bar.width() * b) - 1);
        }
        p.fillRect(zone, zoneColor(db - 0.1));
    }
    // Crête maintenue : un trait.
    if (reading->holdDb > PeakMeter::kFloorDb) {
        const double h = fraction(reading->holdDb);
        p.setPen(QPen(QColor(0xf0, 0xf0, 0xf0), 2));
        if (vertical) {
            const int y = bar.bottom() - int(bar.height() * h);
            p.drawLine(bar.left(), y, bar.right(), y);
        } else {
            const int x = bar.left() + int(bar.width() * h);
            p.drawLine(x, bar.top(), x, bar.bottom());
        }
    }
}

void LevelMeter::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    paintMeter(p, rect(), m_orientation, m_reading);
}

void LevelMeter::mousePressEvent(QMouseEvent* event)
{
    const QRect led = m_orientation == Qt::Vertical ? QRect(0, 0, width(), kLed) : QRect(width() - kLed, 0, kLed, height());
    if (led.adjusted(-3, -3, 3, 3).contains(event->position().toPoint()))
        emit clipResetRequested();
    QWidget::mousePressEvent(event);
}

} // namespace cueba::ui
