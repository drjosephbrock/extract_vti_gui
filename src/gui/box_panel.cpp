#include "gui/box_panel.h"

#include "app/jobs.h"
#include "gui/action_icons.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {

QDoubleSpinBox* spin(double lo, double hi, int decimals)
{
    auto* s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(decimals);
    s->setKeyboardTracking(false);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    s->setMinimumWidth(60);
    return s;
}

QWidget* row(QWidget* a, QWidget* b, QWidget* c)
{
    auto* w = new QWidget;
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    for (QWidget* x : {a, b, c})
        l->addWidget(x);
    return w;
}

QString bytesText(double bytes)
{
    if (bytes >= 1e9)
        return QStringLiteral("%1 GB").arg(bytes / 1e9, 0, 'f', 2);
    return QStringLiteral("%1 MB").arg(bytes / 1e6, 0, 'f', 1);
}

} // namespace

BoxPanel::BoxPanel(Project* project, QWidget* parent)
    : QWidget(parent)
    , m_project(project)
{
    m_list = new QListWidget;
    m_list->setObjectName(QStringLiteral("boxList"));
    auto* add = new QPushButton(tr("New..."));
    m_duplicate = new QPushButton(tr("Duplicate"));
    m_delete = new QPushButton(tr("Delete"));
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(add);
    buttons->addWidget(m_duplicate);
    buttons->addWidget(m_delete);

    m_form = new QGroupBox;
    auto* form = new QFormLayout(m_form);
    m_name = new QLineEdit;
    form->addRow(tr("Name"), m_name);
    constexpr double big = 1e12;
    for (int a = 0; a < 3; ++a) {
        m_center[a] = spin(-big, big, 4);
        m_size[a] = spin(0.0, big, 4);
        m_rotation[a] = spin(-180.0, 180.0, 3);
        m_slice[a] = new QSlider(Qt::Horizontal);
        m_slice[a]->setRange(0, 1000);
    }
    form->addRow(tr("Centre"), row(m_center[0], m_center[1], m_center[2]));
    form->addRow(tr("Size"), row(m_size[0], m_size[1], m_size[2]));
    form->addRow(tr("Rotation (°)"), row(m_rotation[0], m_rotation[1], m_rotation[2]));
    m_voxel = spin(1e-12, big, 6);
    m_suggest = new QPushButton(tr("Suggest"));
    m_suggest->setToolTip(tr("(box volume / centroids in it)^(1/3), to two significant digits"));
    auto* voxelRow = new QWidget;
    auto* vl = new QHBoxLayout(voxelRow);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->addWidget(m_voxel, 1);
    vl->addWidget(m_suggest);
    form->addRow(tr("Voxel size"), voxelRow);
    m_info = new QLabel;
    m_info->setWordWrap(false); // explicit line breaks: a fixed height the form can lay out
    form->addRow(QString(), m_info);
    m_mode = new QComboBox;
    m_mode->addItems({tr("Slices"), tr("Volume")});
    form->addRow(tr("Display"), m_mode);
    for (int a = 0; a < 3; ++a)
        form->addRow(tr("Slice %1").arg(QChar('x' + a)), m_slice[a]);
    m_visible = new QCheckBox(tr("Visible"));
    m_visible->setToolTip(tr("Show this box: its outline, gizmo and preview"));
    m_outline = new QCheckBox(tr("Outline"));
    m_outline->setToolTip(tr("Show this box's outline and gizmo; its preview stays either way"));
    m_color = new QToolButton;
    m_color->setToolTip(tr("Outline colour..."));
    auto* look = new QWidget;
    auto* ll = new QHBoxLayout(look);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->addWidget(m_visible);
    ll->addWidget(m_outline);
    ll->addStretch();
    ll->addWidget(m_color);
    form->addRow(QString(), look);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_list, 1);
    layout->addLayout(buttons);
    // The form scrolls rather than squeezing its rows when the dock is short.
    auto* scroll = new QScrollArea;
    scroll->setWidget(m_form);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(scroll, 2);

    // ---- Edits: one undoable command per committed field ----
    connect(add, &QPushButton::clicked, this, &BoxPanel::newBoxRequested);
    connect(m_duplicate, &QPushButton::clicked, this, [this] {
        const BoxItem* b = m_project->box(m_project->selectedBox());
        if (!b)
            return;
        BoxItem copy = *b;
        copy.id = m_project->newBoxId();
        copy.name = b->name + tr(" copy");
        m_project->addBox(copy);
    });
    connect(m_delete, &QPushButton::clicked, this, [this] { m_project->deleteBox(m_project->selectedBox()); });
    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        const QString name = m_name->text().trimmed();
        if (!name.isEmpty())
            commit(tr("Rename box"), [&](BoxItem& b) { b.name = name; });
    });
    for (int a = 0; a < 3; ++a) {
        connect(m_center[a], &QDoubleSpinBox::valueChanged, this, [this, a](double v) {
            commit(tr("Move box"), [&](BoxItem& b) { b.geometry.center[a] = v; });
        });
        connect(m_size[a], &QDoubleSpinBox::valueChanged, this, [this, a](double v) {
            commit(tr("Resize box"), [&](BoxItem& b) { b.geometry.voxels[a] = voxelsToCover(v, b.geometry.voxelSize); });
        });
        connect(m_rotation[a], &QDoubleSpinBox::valueChanged, this, [this](double) {
            const Quaternion::Vec3 e{m_rotation[0]->value(), m_rotation[1]->value(), m_rotation[2]->value()};
            m_euler[m_project->selectedBox()] = e;
            commit(tr("Rotate box"), [&](BoxItem& b) { b.geometry.orientation = Quaternion::fromEulerDegrees(e); });
        });
        // A slider drag updates live and is one undo step, like a gizmo drag.
        connect(m_slice[a], &QSlider::sliderPressed, this, [this] {
            if (const BoxItem* b = m_project->box(m_project->selectedBox()))
                m_sliderStart = *b;
        });
        connect(m_slice[a], &QSlider::valueChanged, this, [this, a](int v) {
            if (m_refreshing)
                return;
            if (!m_slice[a]->isSliderDown()) {
                commit(tr("Move slice"), [&](BoxItem& b) { b.slices[a] = v / 1000.0; });
                return;
            }
            if (const BoxItem* b = m_project->box(m_project->selectedBox())) {
                BoxItem live = *b;
                live.slices[a] = v / 1000.0;
                m_project->previewEdit(live);
            }
        });
        connect(m_slice[a], &QSlider::sliderReleased, this, [this] {
            if (m_sliderStart)
                m_project->finishLiveEdit(*m_sliderStart, tr("Move slice"));
            m_sliderStart.reset();
        });
    }
    connect(m_voxel, &QDoubleSpinBox::valueChanged, this, [this](double h) {
        // ADR 0007: the extent is rounded up so the box still covers what was drawn.
        commit(tr("Voxel size"), [&](BoxItem& b) {
            b.geometry = ExtractionBox::around(b.geometry.center, b.geometry.size(), h, b.geometry.orientation);
        });
    });
    connect(m_suggest, &QPushButton::clicked, this, [this] {
        const BoxItem* b = m_project->box(m_project->selectedBox());
        if (!b || !m_project->grid())
            return;
        const ExtractionBox::Vec3 s = b->geometry.size();
        const double h = suggestVoxelSize(s[0] * s[1] * s[2], countInside(b->geometry, m_project->grid()->centroids));
        if (h > 0.0)
            m_voxel->setValue(h);
    });
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this](int i) {
        commit(tr("Display mode"), [&](BoxItem& b) { b.mode = i == 1 ? DisplayMode::Volume : DisplayMode::Slices; });
    });
    connect(m_visible, &QCheckBox::toggled, this, [this](bool on) {
        commit(on ? tr("Show box") : tr("Hide box"), [&](BoxItem& b) { b.visible = on; });
    });
    connect(m_outline, &QCheckBox::toggled, this, [this](bool on) {
        commit(on ? tr("Show outline") : tr("Hide outline"), [&](BoxItem& b) { b.outline = on; });
    });
    connect(m_color, &QToolButton::clicked, this, [this] {
        const BoxItem* b = m_project->box(m_project->selectedBox());
        if (!b)
            return;
        const QColor c = QColorDialog::getColor(b->color, this, tr("Box colour"));
        if (c.isValid())
            commit(tr("Box colour"), [&](BoxItem& x) { x.color = c; });
    });

    // ---- Following the project ----
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_refreshing)
            return;
        const auto& boxes = m_project->boxes();
        m_project->setSelectedBox(row >= 0 && row < static_cast<int>(boxes.size()) ? boxes[static_cast<size_t>(row)].id : -1);
    });
    connect(m_project, &Project::boxesChanged, this, &BoxPanel::rebuildList);
    connect(m_project, &Project::boxChanged, this, [this](int) { rebuildList(); });
    connect(m_project, &Project::previewChanged, this, [this](int) { rebuildList(); });
    connect(m_project, &Project::selectionChanged, this, [this](int) { rebuildList(); });
    connect(m_project, &Project::datafileChanged, this, &BoxPanel::refreshForm);
    rebuildList();
}

void BoxPanel::commit(const QString& text, const std::function<void(BoxItem&)>& change)
{
    if (m_refreshing)
        return;
    const BoxItem* b = m_project->box(m_project->selectedBox());
    if (!b)
        return;
    BoxItem after = *b;
    change(after);
    m_project->editBox(after, text);
}

void BoxPanel::rebuildList()
{
    m_refreshing = true;
    m_list->clear();
    int current = -1;
    for (const BoxItem& b : m_project->boxes()) {
        QString text = b.name;
        if (m_project->isStale(b.id))
            text += tr("   (stale)");
        auto* item = new QListWidgetItem(colorSwatch(b.color), text);
        if (!b.visible)
            item->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
        m_list->addItem(item);
        if (b.id == m_project->selectedBox())
            current = m_list->count() - 1;
    }
    m_list->setCurrentRow(current);
    m_refreshing = false;
    refreshForm();
}

QString BoxPanel::infoText(const BoxItem& b) const
{
    const ExtractionBox& g = b.geometry;
    const double voxels = double(g.numVoxels());
    int arrays = 0;
    bool velocity = false;
    if (const us3d::DataFile* data = m_project->datafile()) {
        const auto& names = data->variables();
        arrays = m_project->exportSettings.variables.empty() ? static_cast<int>(names.size())
                                                             : static_cast<int>(m_project->exportSettings.variables.size());
        velocity = m_project->exportSettings.velocity && std::count_if(names.begin(), names.end(), [](const std::string& n) {
                       return n == "u" || n == "v" || n == "w";
                   }) == 3;
    }
    const double bytes = voxels * ((arrays + (velocity ? 3 : 0)) * (m_project->exportSettings.float64 ? 8 : 4) + 1);
    QString text = tr("%1 × %2 × %3 = %L4 voxels").arg(g.voxels[0]).arg(g.voxels[1]).arg(g.voxels[2]).arg(g.numVoxels());
    if (arrays > 0)
        text += tr("\nabout %1 exported").arg(bytesText(bytes));
    if (g.numVoxels() > jobs::kVoxelBudget) {
        const ExtractionBox p = jobs::previewGeometry(g);
        text += tr("\nOver the %L1-voxel budget:\npreviewed at %2, voxel size %3")
                    .arg(jobs::kVoxelBudget)
                    .arg(QStringLiteral("%1 × %2 × %3").arg(p.voxels[0]).arg(p.voxels[1]).arg(p.voxels[2]))
                    .arg(p.voxelSize, 0, 'g', 4);
    }
    return text;
}

void BoxPanel::refreshForm()
{
    const BoxItem* b = m_project->box(m_project->selectedBox());
    m_form->setEnabled(b != nullptr);
    m_duplicate->setEnabled(b != nullptr);
    m_delete->setEnabled(b != nullptr);
    if (!b) {
        m_form->setTitle(tr("No box selected"));
        m_info->clear();
        return;
    }
    m_refreshing = true;
    m_form->setTitle(b->name);
    if (!m_name->hasFocus())
        m_name->setText(b->name);
    const ExtractionBox& g = b->geometry;
    const ExtractionBox::Vec3 s = g.size();
    const Quaternion::Vec3 e = g.orientation.toEulerDegrees(m_euler[b->id]);
    m_euler[b->id] = e;
    for (int a = 0; a < 3; ++a) {
        m_center[a]->setValue(g.center[a]);
        m_size[a]->setValue(s[a]);
        m_rotation[a]->setValue(e[a]);
        m_slice[a]->setValue(static_cast<int>(std::lround(b->slices[a] * 1000)));
        m_slice[a]->setEnabled(b->mode == DisplayMode::Slices);
    }
    m_voxel->setValue(g.voxelSize);
    m_info->setText(infoText(*b));
    m_mode->setCurrentIndex(b->mode == DisplayMode::Volume ? 1 : 0);
    m_visible->setChecked(b->visible);
    m_outline->setChecked(b->outline);
    m_outline->setEnabled(b->visible); // a hidden box has no outline to show
    m_color->setIcon(colorSwatch(b->color));
    m_refreshing = false;
}
