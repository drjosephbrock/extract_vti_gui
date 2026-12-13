#include "gui/zone_panel.h"

#include "gui/action_icons.h"

#include <QColorDialog>
#include <QHeaderView>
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
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_table);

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
    rebuild();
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
