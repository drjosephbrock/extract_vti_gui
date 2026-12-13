// Copied from solver_set_bcs (src/gui/action_icons.cpp), 2026-12-12.
#include "gui/action_icons.h"

#include <QFile>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

namespace {

// Adds the SVG at `path`, tinted, at several sizes (so toolbars and high-DPI screens pick a sharp
// one; Qt derives the disabled look from these). False if it can't be read.
bool addSvg(QIcon& icon, const QString& path, const QColor& foreground, QIcon::State state)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QByteArray svg = file.readAll();
    svg.replace("currentColor", foreground.name().toUtf8());
    QSvgRenderer renderer(svg);
    if (!renderer.isValid())
        return false;
    for (const int size : {16, 18, 24, 32, 36, 48, 64}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        renderer.render(&painter);
        painter.end();
        icon.addPixmap(pixmap, QIcon::Normal, state);
    }
    return true;
}

} // namespace

// As L3Dv2's (src/gui/action_icons.cpp, 2026-12-13): a checkable action may show <id>_on.svg while checked.
QIcon actionIcon(const QString& id, const QColor& foreground)
{
    QString base = QStringLiteral(":/icons/%1").arg(id);
    if (!QFile::exists(base + ".svg"))
        base = QStringLiteral(":/icons/%1").arg(id.section('.', 1));
    QIcon icon;
    if (!addSvg(icon, base + ".svg", foreground, QIcon::Off))
        return {};
    if (QFile::exists(base + "_on.svg"))
        addSvg(icon, base + "_on.svg", foreground, QIcon::On);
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
