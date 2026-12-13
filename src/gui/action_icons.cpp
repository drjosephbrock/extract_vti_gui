// Copied from solver_set_bcs (src/gui/action_icons.cpp), 2026-12-12.
#include "gui/action_icons.h"

#include <QFile>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

QIcon actionIcon(const QString& id, const QColor& foreground)
{
    QString path = QStringLiteral(":/icons/%1.svg").arg(id);
    if (!QFile::exists(path))
        path = QStringLiteral(":/icons/%1.svg").arg(id.section('.', 1));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QByteArray svg = file.readAll();
    svg.replace("currentColor", foreground.name().toUtf8());
    QSvgRenderer renderer(svg);
    if (!renderer.isValid())
        return {};

    // Pre-render several sizes so toolbars and high-DPI screens pick a sharp one; Qt derives the
    // disabled look from these.
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        renderer.render(&painter);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

QIcon colorSwatch(const QColor& color)
{
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color.darker(160), 1.0));
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(1.5, 1.5, 13, 13), 2, 2);
    return QIcon(pixmap);
}
