#include "gui/zone_panel.h"

#include "gui/action_icons.h"

#include <QColorDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

enum Column { kName, kBc, kFaces, kOpacity, kColor, kColumns };

const QColor kWallColor(200, 200, 205);
const QColor kZoneColors[] = {{120, 170, 220}, {230, 160, 90}, {140, 200, 140}, {200, 140, 200}, {220, 200, 110}};

} // namespace

ZonePanel::ZonePanel(QWidget* parent)
    : QWidget(parent)
    , m_table(new QTableWidget(0, kColumns, this))
{
    m_table->setObjectName(QStringLiteral("zones"));
    m_table->setHorizontalHeaderLabels({tr("Zone"), tr("BC"), tr("Faces"), tr("Opacity"), QString()});
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(kName, QHeaderView::Stretch);
    for (const int c : {kBc, kFaces, kColor})
        m_table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    m_showSelected = new QPushButton(tr("Show Selected Only"));
    m_showSelected->setToolTip(tr("Show the selected zones and hide the rest (Cmd/Ctrl- or Shift-click to select several)"));
    m_showSelected->setEnabled(false);
    auto* showAll = new QPushButton(tr("Show All"));
    showAll->setToolTip(tr("Show every zone"));
    connect(m_showSelected, &QPushButton::clicked, this, &ZonePanel::showSelectedOnly);
    connect(showAll, &QPushButton::clicked, this, &ZonePanel::showAll);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this] { m_showSelected->setEnabled(!selectedZones().empty()); });
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QMenu menu;
        menu.addAction(tr("Show Selected Only"), this, &ZonePanel::showSelectedOnly)->setEnabled(!selectedZones().empty());
        menu.addAction(tr("Show All"), this, &ZonePanel::showAll);
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    });

    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(4, 0, 4, 4);
    buttons->addWidget(m_showSelected);
    buttons->addWidget(showAll);
    buttons->addStretch();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_table);
    layout->addLayout(buttons);

    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (m_building || item->column() != kName)
            return;
        const int id = item->data(Qt::UserRole).toInt();
        m_styles[id].visible = item->checkState() == Qt::Checked;
        emit zoneStyleChanged(id, m_styles[id]);
    });
}

void ZonePanel::setZones(const std::vector<us3d::Zone>& zones)
{
    m_zones = zones;
    m_styles.clear();
    const bool anyWall = std::any_of(zones.begin(), zones.end(),
                                     [](const us3d::Zone& z) { return QString::fromStdString(z.name).contains("wall", Qt::CaseInsensitive); });
    size_t other = 0;
    for (const us3d::Zone& z : zones) {
        const bool wall = QString::fromStdString(z.name).contains("wall", Qt::CaseInsensitive);
        Viewport::ZoneStyle s;
        s.visible = wall || !anyWall;
        s.opacity = 1.0;
        s.color = wall ? kWallColor : kZoneColors[other++ % std::size(kZoneColors)];
        m_styles[z.id] = s;
    }
    rebuild();
    for (const auto& [id, s] : m_styles)
        emit zoneStyleChanged(id, s);
}

void ZonePanel::setStyle(int zoneId, const Viewport::ZoneStyle& style)
{
    if (!m_styles.contains(zoneId))
        return;
    m_styles[zoneId] = style;
    // Update that row in place: rebuilding recreates every row's widgets, and the replaced ones
    // could be drawn over the names until the table laid itself out again.
    m_building = true;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem* name = m_table->item(row, kName);
        if (!name || name->data(Qt::UserRole).toInt() != zoneId)
            continue;
        name->setCheckState(style.visible ? Qt::Checked : Qt::Unchecked);
        if (auto* slider = qobject_cast<QSlider*>(m_table->cellWidget(row, kOpacity))) {
            const QSignalBlocker block(slider);
            slider->setValue(static_cast<int>(std::lround(style.opacity * 100)));
        }
        if (auto* color = qobject_cast<QToolButton*>(m_table->cellWidget(row, kColor)))
            color->setIcon(colorSwatch(style.color));
    }
    m_building = false;
    emit zoneStyleChanged(zoneId, style);
}

void ZonePanel::rebuild()
{
    m_building = true;
    m_table->setRowCount(static_cast<int>(m_zones.size()));
    for (int row = 0; row < static_cast<int>(m_zones.size()); ++row) {
        const us3d::Zone& z = m_zones[static_cast<size_t>(row)];
        const Viewport::ZoneStyle& s = m_styles[z.id];
        auto* name = new QTableWidgetItem(QString::fromStdString(z.name));
        name->setData(Qt::UserRole, z.id);
        name->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        name->setCheckState(s.visible ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(row, kName, name);
        m_table->setItem(row, kBc, new QTableWidgetItem(QString::number(z.bcType)));
        m_table->setItem(row, kFaces, new QTableWidgetItem(QString::number(z.endFace - z.firstFace)));

        auto* slider = new QSlider(Qt::Horizontal);
        slider->setRange(0, 100);
        slider->setValue(static_cast<int>(std::lround(s.opacity * 100)));
        slider->setToolTip(tr("Opacity"));
        const int id = z.id;
        connect(slider, &QSlider::valueChanged, this, [this, id](int v) {
            m_styles[id].opacity = v / 100.0;
            emit zoneStyleChanged(id, m_styles[id]);
        });
        m_table->setCellWidget(row, kOpacity, slider);

        auto* color = new QToolButton;
        color->setIcon(colorSwatch(s.color));
        color->setAutoRaise(true);
        color->setToolTip(tr("Colour..."));
        connect(color, &QToolButton::clicked, this, [this, id, color] {
            const QColor c = QColorDialog::getColor(m_styles[id].color, this, tr("Zone colour"));
            if (!c.isValid())
                return;
            m_styles[id].color = c;
            color->setIcon(colorSwatch(c));
            emit zoneStyleChanged(id, m_styles[id]);
        });
        m_table->setCellWidget(row, kColor, color);
    }
    m_building = false;
}

void ZonePanel::showSelectedOnly()
{
    const std::vector<int> selected = selectedZones();
    if (!selected.empty())
        showZones(selected);
}

void ZonePanel::showAll()
{
    std::vector<int> all;
    for (const us3d::Zone& z : m_zones)
        all.push_back(z.id);
    showZones(all);
}

void ZonePanel::showZones(const std::vector<int>& ids)
{
    // Ticks the rows in place (no rebuild), so the selection stays for the next step.
    m_building = true;
    std::vector<int> changed;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem* name = m_table->item(row, kName);
        const int id = name->data(Qt::UserRole).toInt();
        const bool on = std::find(ids.begin(), ids.end(), id) != ids.end();
        if (m_styles[id].visible == on)
            continue;
        m_styles[id].visible = on;
        name->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        changed.push_back(id);
    }
    m_building = false;
    for (const int id : changed)
        emit zoneStyleChanged(id, m_styles[id]);
}

std::vector<int> ZonePanel::selectedZones() const
{
    std::vector<int> ids;
    for (const QModelIndex& index : m_table->selectionModel()->selectedRows())
        ids.push_back(m_zones[static_cast<size_t>(index.row())].id);
    return ids;
}

std::vector<int> ZonePanel::visibleZones() const
{
    std::vector<int> ids;
    for (const auto& [id, s] : m_styles)
        if (s.visible && s.opacity > 0.0)
            ids.push_back(id);
    return ids;
}
