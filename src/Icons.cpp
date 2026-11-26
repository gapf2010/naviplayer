#include "Icons.h"

#include <QColor>
#include <QPainter>
#include <QPen>
#include <QPixmap>

namespace {

QPixmap render(int size, bool playing)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);

    const qreal margin = size * 0.06;
    const QRectF r(margin, margin, size - 2 * margin, size - 2 * margin);
    const QPointF c = r.center();

    p.setPen(Qt::NoPen);
    p.setBrush(playing ? QColor(0x2f, 0x6f, 0xde) : QColor(0x8a, 0x8f, 0x98));
    p.drawEllipse(r);

    QPen groove(QColor(255, 255, 255, 110));
    groove.setWidthF(qMax<qreal>(1.0, size * 0.045));
    p.setPen(groove);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, r.width() * 0.33, r.height() * 0.33);

    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(c, r.width() * 0.12, r.height() * 0.12);
    return pm;
}

} // namespace

QIcon Icons::appIcon(bool playing)
{
    QIcon icon;
    for (int s : {16, 22, 24, 32, 48, 64, 128, 256})
        icon.addPixmap(render(s, playing));
    return icon;
}
