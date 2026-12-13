#include "gui/dialogs.h"

#include "app/jobs.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace {

QDoubleSpinBox* number(double value)
{
    auto* s = new QDoubleSpinBox;
    s->setRange(-1e12, 1e12);
    s->setDecimals(6);
    s->setValue(value);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    return s;
}

QWidget* triple(QDoubleSpinBox* const (&s)[3])
{
    auto* w = new QWidget;
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    for (QDoubleSpinBox* x : s)
        l->addWidget(x);
    return w;
}

QDialogButtonBox* okCancel(QDialog* dialog, const QString& ok)
{
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(ok);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return buttons;
}

} // namespace

// ---------------------------------------------------------------------------------------------

NewBoxDialog::NewBoxDialog(bool haveSelectedZones, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("New Box"));
    m_mode = new QButtonGroup(this);
    auto* selected = new QRadioButton(tr("Around the zones selected in the zone list"));
    auto* visible = new QRadioButton(tr("Around every visible zone"));
    auto* typed = new QRadioButton(tr("Centre and size:"));
    m_mode->addButton(selected, int(Mode::SelectedZones));
    m_mode->addButton(visible, int(Mode::VisibleZones));
    m_mode->addButton(typed, int(Mode::Typed));
    selected->setEnabled(haveSelectedZones);
    (haveSelectedZones ? selected : visible)->setChecked(true);

    m_margin = new QDoubleSpinBox;
    m_margin->setRange(0.0, 1000.0);
    m_margin->setSuffix(QStringLiteral(" %"));
    m_margin->setValue(10.0);
    m_margin->setToolTip(tr("Added on every side, as a share of the zones' largest extent"));
    for (int a = 0; a < 3; ++a) {
        m_center[a] = number(0.0);
        m_size[a] = number(1.0);
    }

    auto* form = new QFormLayout;
    form->addRow(tr("Margin"), m_margin);
    auto* typedForm = new QFormLayout;
    typedForm->addRow(tr("Centre"), triple(m_center));
    typedForm->addRow(tr("Size"), triple(m_size));
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(selected);
    layout->addWidget(visible);
    layout->addLayout(form);
    layout->addWidget(typed);
    layout->addLayout(typedForm);
    layout->addWidget(new QLabel(tr("The voxel size starts at Suggest; edit it in the box editor.")));
    layout->addWidget(okCancel(this, tr("Create")));
}

NewBoxDialog::Mode NewBoxDialog::mode() const
{
    return Mode(m_mode->checkedId());
}

double NewBoxDialog::marginFraction() const
{
    return m_margin->value() / 100.0;
}

ExtractionBox::Vec3 NewBoxDialog::center() const
{
    return {m_center[0]->value(), m_center[1]->value(), m_center[2]->value()};
}

ExtractionBox::Vec3 NewBoxDialog::size() const
{
    return {m_size[0]->value(), m_size[1]->value(), m_size[2]->value()};
}

// ---------------------------------------------------------------------------------------------

ExportDialog::ExportDialog(const Project& project, QWidget* parent)
    : QDialog(parent)
    , m_project(project)
{
    setWindowTitle(tr("Export VTI"));
    const Project::ExportSettings& s = project.exportSettings;

    m_folder = new QLineEdit(s.folder.isEmpty() ? QFileInfo(project.datafile() ? QString::fromStdString(project.datafile()->path().string())
                                                                               : project.gridPath())
                                                       .absolutePath()
                                                 : s.folder);
    auto* browse = new QPushButton(tr("Browse..."));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Export to"), m_folder->text());
        if (!dir.isEmpty())
            m_folder->setText(dir);
    });
    auto* folderRow = new QHBoxLayout;
    folderRow->addWidget(m_folder, 1);
    folderRow->addWidget(browse);
    m_pattern = new QLineEdit(s.pattern);
    m_pattern->setToolTip(tr("{box}: box name, {data}: datafile name, {run}: run"));

    m_boxes = new QListWidget;
    for (const BoxItem& b : project.boxes()) {
        auto* item = new QListWidgetItem(QStringLiteral("%1   (%2 × %3 × %4)")
                                             .arg(b.name)
                                             .arg(b.geometry.voxels[0])
                                             .arg(b.geometry.voxels[1])
                                             .arg(b.geometry.voxels[2]));
        item->setData(Qt::UserRole, b.id);
        item->setCheckState(b.visible ? Qt::Checked : Qt::Unchecked);
        m_boxes->addItem(item);
    }
    m_variables = new QListWidget;
    if (const us3d::DataFile* data = project.datafile())
        for (int v = 0; v < static_cast<int>(data->variables().size()); ++v) {
            auto* item = new QListWidgetItem(QString::fromStdString(data->variables()[static_cast<size_t>(v)]));
            item->setData(Qt::UserRole, v);
            const bool on = s.variables.empty() || std::find(s.variables.begin(), s.variables.end(), v) != s.variables.end();
            item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            m_variables->addItem(item);
        }
    m_precision = new QComboBox;
    m_precision->addItems({tr("Float32"), tr("Float64")});
    m_precision->setCurrentIndex(s.float64 ? 1 : 0);
    m_velocity = new QCheckBox(tr("Also write u, v, w as a \"velocity\" vector"));
    m_velocity->setChecked(s.velocity);

    auto* form = new QFormLayout;
    form->addRow(tr("Folder"), folderRow);
    form->addRow(tr("File names"), m_pattern);
    form->addRow(tr("Precision"), m_precision);
    auto* lists = new QHBoxLayout;
    auto* boxGroup = new QGroupBox(tr("Boxes"));
    (new QVBoxLayout(boxGroup))->addWidget(m_boxes);
    auto* varGroup = new QGroupBox(tr("Variables"));
    (new QVBoxLayout(varGroup))->addWidget(m_variables);
    lists->addWidget(boxGroup);
    lists->addWidget(varGroup);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addLayout(lists, 1);
    layout->addWidget(m_velocity);
    layout->addWidget(new QLabel(tr("Run: %1. Each box is written at its full voxel size, plus an Int8 \"mask\".")
                                     .arg(project.run())));
    layout->addWidget(okCancel(this, tr("Export")));
    resize(560, 440);
}

Project::ExportSettings ExportDialog::settings() const
{
    Project::ExportSettings s;
    s.folder = m_folder->text();
    s.pattern = m_pattern->text().trimmed().isEmpty() ? Project::ExportSettings{}.pattern : m_pattern->text().trimmed();
    for (int i = 0; i < m_variables->count(); ++i)
        if (m_variables->item(i)->checkState() == Qt::Checked)
            s.variables.push_back(m_variables->item(i)->data(Qt::UserRole).toInt());
    s.float64 = m_precision->currentIndex() == 1;
    s.velocity = m_velocity->isChecked();
    return s;
}

std::vector<int> ExportDialog::boxes() const
{
    std::vector<int> ids;
    for (int i = 0; i < m_boxes->count(); ++i)
        if (m_boxes->item(i)->checkState() == Qt::Checked)
            ids.push_back(m_boxes->item(i)->data(Qt::UserRole).toInt());
    return ids;
}

void ExportDialog::accept()
{
    if (boxes().empty()) {
        QMessageBox::warning(this, windowTitle(), tr("Tick at least one box."));
        return;
    }
    if (!QDir(m_folder->text()).exists()) {
        QMessageBox::warning(this, windowTitle(), tr("The folder %1 doesn't exist.").arg(m_folder->text()));
        return;
    }
    // One confirmation listing the files that would be replaced (ADR 0010).
    QStringList existing;
    for (const int id : boxes()) {
        const BoxItem* b = m_project.box(id);
        const QString file = QDir(m_folder->text())
                                 .filePath(jobs::exportFileName(settings().pattern, b->name,
                                                                QString::fromStdString(m_project.datafile()->path().string()),
                                                                m_project.run()));
        if (QFileInfo::exists(file))
            existing << QFileInfo(file).fileName();
    }
    if (!existing.isEmpty() &&
        QMessageBox::question(this, windowTitle(), tr("Replace these files?\n\n%1").arg(existing.join('\n'))) != QMessageBox::Yes)
        return;
    QDialog::accept();
}
