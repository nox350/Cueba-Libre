#include "CueIcons.h"

#include "Theme.h"
#include "model/BuiltinCueTypes.h"

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <functional>

namespace cueba::ui {

namespace {

QIcon draw(const std::function<void(QPainter&)>& paint)
{
    QIcon icon;
    for (int size : {16, 32}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(size / 16.0, size / 16.0);
        paint(p);
        icon.addPixmap(pm);
    }
    return icon;
}

QPen pen(unsigned rgb, qreal width = 1.4) { return QPen(QColor(rgb), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin); }

QIcon makeIcon(const CueTypeId& type)
{
    if (type == cuetype::Memo)
        return draw([](QPainter& p) { // feuille avec lignes
            p.setPen(pen(theme::kText));
            p.drawRoundedRect(QRectF(3, 2, 10, 12), 1.5, 1.5);
            for (qreal y : {5.5, 8.0, 10.5})
                p.drawLine(QPointF(5.5, y), QPointF(10.5, y));
        });
    if (type == cuetype::Wait)
        return draw([](QPainter& p) { // cadran
            p.setPen(pen(theme::kWaiting));
            p.drawEllipse(QRectF(2.5, 2.5, 11, 11));
            p.drawLine(QPointF(8, 8), QPointF(8, 4.5));
            p.drawLine(QPointF(8, 8), QPointF(10.5, 9.5));
        });
    if (type == cuetype::Group)
        return draw([](QPainter& p) { // cadres empilés (couleur distincte de la sélection)
            p.setPen(pen(0xa5b4fc));
            p.drawRect(QRectF(2, 5, 9, 8));
            p.drawPolyline(QPolygonF({QPointF(5, 5), QPointF(5, 2.5), QPointF(14, 2.5), QPointF(14, 10), QPointF(11, 10)}));
        });
    if (type == cuetype::Start)
        return draw([](QPainter& p) { // flèche pleine
            QPainterPath path;
            path.addPolygon(QPolygonF({QPointF(4, 2.5), QPointF(13, 8), QPointF(4, 13.5)}));
            path.closeSubpath();
            p.fillPath(path, QColor(theme::kRunning));
        });
    if (type == cuetype::Stop)
        return draw([](QPainter& p) { p.fillRect(QRectF(3.5, 3.5, 9, 9), QColor(theme::kFailure)); });
    if (type == cuetype::Audio)
        return draw([](QPainter& p) { // haut-parleur et onde
            QPainterPath body;
            body.addPolygon(QPolygonF({QPointF(2.5, 6), QPointF(5, 6), QPointF(8.5, 3), QPointF(8.5, 13), QPointF(5, 10),
                                       QPointF(2.5, 10)}));
            body.closeSubpath();
            p.fillPath(body, QColor(0x5eead4));
            p.setPen(pen(0x5eead4));
            p.drawArc(QRectF(7.5, 5, 5, 6), -60 * 16, 120 * 16);
            p.drawArc(QRectF(7.5, 3, 8, 10), -55 * 16, 110 * 16);
        });
    return draw([](QPainter& p) {
        p.setPen(pen(theme::kMuted));
        p.drawEllipse(QRectF(2.5, 2.5, 11, 11));
        QFont f = p.font();
        f.setPixelSize(9);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRectF(2.5, 2.5, 11, 11), Qt::AlignCenter, QStringLiteral("?"));
    });
}

} // namespace

QIcon cueTypeIcon(const CueTypeId& type)
{
    static QHash<QString, QIcon> cache;
    auto it = cache.find(type);
    if (it == cache.end())
        it = cache.insert(type, makeIcon(type));
    return *it;
}

QColor cueColorValue(CueColor color)
{
    switch (color) {
    case CueColor::None: return {};
    case CueColor::Red: return QColor(0xe5484d);
    case CueColor::Orange: return QColor(0xf08c2e);
    case CueColor::Yellow: return QColor(0xe8c547);
    case CueColor::Green: return QColor(0x46a758);
    case CueColor::Blue: return QColor(0x3e8ed0);
    case CueColor::Purple: return QColor(0x9b6bd6);
    }
    return {};
}

QString cueColorName(CueColor color)
{
    switch (color) {
    case CueColor::None: return QStringLiteral("Aucune");
    case CueColor::Red: return QStringLiteral("Rouge");
    case CueColor::Orange: return QStringLiteral("Orange");
    case CueColor::Yellow: return QStringLiteral("Jaune");
    case CueColor::Green: return QStringLiteral("Vert");
    case CueColor::Blue: return QStringLiteral("Bleu");
    case CueColor::Purple: return QStringLiteral("Violet");
    }
    return {};
}

QIcon colorChip(CueColor color)
{
    static QHash<int, QIcon> cache;
    const int key = static_cast<int>(color);
    if (!cache.contains(key)) {
        const QColor c = cueColorValue(color);
        cache.insert(key, draw([c](QPainter& p) {
            if (c.isValid()) {
                p.setBrush(c);
                p.setPen(Qt::NoPen);
                p.drawEllipse(QRectF(3, 3, 10, 10));
            } else {
                p.setPen(pen(theme::kMuted, 1.2));
                p.drawEllipse(QRectF(3.5, 3.5, 9, 9));
                p.drawLine(QPointF(5, 11), QPointF(11, 5));
            }
        }));
    }
    return cache.value(key);
}

QIcon playheadIcon()
{
    static const QIcon icon = draw([](QPainter& p) {
        QPainterPath path;
        path.addPolygon(QPolygonF({QPointF(5, 3), QPointF(12, 8), QPointF(5, 13)}));
        path.closeSubpath();
        p.fillPath(path, QColor(theme::kAccent).lighter(130));
    });
    return icon;
}

} // namespace cueba::ui
