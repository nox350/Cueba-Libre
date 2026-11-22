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
        return draw([](QPainter& p) { // cadres empilés
            p.setPen(pen(theme::kAccent));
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
