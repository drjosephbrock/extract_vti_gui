#include "app/project.h"

#include <QUndoCommand>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {

// Before and after of one box: add (no before), delete (no after) or edit (both).
class BoxCommand : public QUndoCommand {
public:
    BoxCommand(Project* project, std::optional<BoxItem> before, std::optional<BoxItem> after, size_t index,
               const QString& text)
        : QUndoCommand(text)
        , m_project(project)
        , m_before(std::move(before))
        , m_after(std::move(after))
        , m_index(index)
    {
    }
    void redo() override { apply(m_before, m_after); }
    void undo() override { apply(m_after, m_before); }

private:
    void apply(const std::optional<BoxItem>& from, const std::optional<BoxItem>& to)
    {
        if (from && to)
            m_project->replaceBox(*to);
        else if (to)
            m_project->insertBoxAt(m_index, *to);
        else if (from)
            m_project->removeBoxById(from->id);
    }

    Project* m_project;
    std::optional<BoxItem> m_before, m_after;
    size_t m_index;
};

const QColor kBoxColors[] = {{230, 120, 30}, {40, 150, 220}, {140, 80, 200}, {40, 170, 100}, {220, 60, 120}, {150, 150, 40}};

} // namespace

bool sameGeometry(const ExtractionBox& a, const ExtractionBox& b)
{
    const Quaternion& p = a.orientation;
    const Quaternion& q = b.orientation;
    return a.center == b.center && a.voxelSize == b.voxelSize && a.voxels == b.voxels && p.w == q.w && p.x == q.x &&
           p.y == q.y && p.z == q.z;
}

Project::Project(QObject* parent)
    : QObject(parent)
{
}

Project::~Project() = default;

// ---- Grid and datafile ----

void Project::setGrid(LoadedGrid grid)
{
    m_undo.clear();
    m_boxes.clear();
    m_previews.clear();
    m_selected = -1;
    m_data.reset();
    m_run.clear();
    m_colored = -1;
    m_grid = std::move(grid);
    emit gridChanged();
    emit boxesChanged();
    emit selectionChanged(-1);
    emit datafileChanged();
}

void Project::setDatafile(std::shared_ptr<const us3d::DataFile> data)
{
    if (!grid())
        throw std::runtime_error("open a grid first");
    const std::string run = data->runs().back(); // the latest run
    data->checkMatches(run, *grid());
    const QString oldName = m_data && m_colored >= 0 ? variableName(m_colored) : QString();
    m_data = std::move(data);
    m_run = QString::fromStdString(run);
    // Keep colouring by the same variable name if the new file has it; else temperature, else the first.
    const std::vector<std::string>& names = m_data->variables();
    const auto find = [&](const QString& name) {
        const auto it = std::find(names.begin(), names.end(), name.toStdString());
        return it == names.end() ? -1 : static_cast<int>(it - names.begin());
    };
    m_colored = find(oldName);
    if (m_colored < 0)
        m_colored = find(QStringLiteral("T"));
    if (m_colored < 0)
        m_colored = names.empty() ? -1 : 0;
    markAllStale();
    emit datafileChanged();
    emit runChanged();
    emit coloredVariableChanged();
}

void Project::setRun(const QString& run)
{
    if (run == m_run || !m_data)
        return;
    m_data->checkMatches(run.toStdString(), *grid());
    m_run = run;
    markAllStale();
    emit runChanged();
}

void Project::setColoredVariable(int variable)
{
    if (variable == m_colored)
        return;
    m_colored = variable;
    markAllStale();
    emit coloredVariableChanged();
}

QString Project::variableName(int variable) const
{
    if (!m_data || variable < 0 || variable >= static_cast<int>(m_data->variables().size()))
        return {};
    return QString::fromStdString(m_data->variables()[static_cast<size_t>(variable)]);
}

// ---- Boxes ----

const BoxItem* Project::box(int id) const
{
    const auto it = std::find_if(m_boxes.begin(), m_boxes.end(), [id](const BoxItem& b) { return b.id == id; });
    return it == m_boxes.end() ? nullptr : &*it;
}

size_t Project::indexOf(int id) const
{
    const auto it = std::find_if(m_boxes.begin(), m_boxes.end(), [id](const BoxItem& b) { return b.id == id; });
    return static_cast<size_t>(it - m_boxes.begin());
}

QString Project::nextBoxName() const
{
    for (int n = 1;; ++n) {
        const QString name = QStringLiteral("Box %1").arg(n);
        if (std::none_of(m_boxes.begin(), m_boxes.end(), [&](const BoxItem& b) { return b.name == name; }))
            return name;
    }
}

QColor Project::nextBoxColor() const
{
    return kBoxColors[m_boxes.size() % std::size(kBoxColors)];
}

void Project::addBox(const BoxItem& box)
{
    m_undo.push(new BoxCommand(this, std::nullopt, box, m_boxes.size(), tr("New %1").arg(box.name)));
}

void Project::editBox(const BoxItem& after, const QString& text)
{
    const BoxItem* before = box(after.id);
    if (!before)
        return;
    m_undo.push(new BoxCommand(this, *before, after, indexOf(after.id), text));
}

void Project::deleteBox(int id)
{
    const BoxItem* b = box(id);
    if (!b)
        return;
    m_undo.push(new BoxCommand(this, *b, std::nullopt, indexOf(id), tr("Delete %1").arg(b->name)));
}

void Project::previewEdit(const BoxItem& b)
{
    replaceBox(b);
}

void Project::finishLiveEdit(const BoxItem& before, const QString& text)
{
    const BoxItem* now = box(before.id);
    if (!now)
        return;
    const BoxItem after = *now;
    m_undo.push(new BoxCommand(this, before, after, indexOf(before.id), text)); // redo re-applies `after`
}

void Project::insertBoxAt(size_t index, const BoxItem& b)
{
    m_boxes.insert(m_boxes.begin() + static_cast<std::ptrdiff_t>(std::min(index, m_boxes.size())), b);
    markStale(b.id);
    emit boxesChanged();
    setSelectedBox(b.id);
}

void Project::removeBoxById(int id)
{
    const size_t i = indexOf(id);
    if (i >= m_boxes.size())
        return;
    m_boxes.erase(m_boxes.begin() + static_cast<std::ptrdiff_t>(i));
    m_previews.erase(id);
    if (m_selected == id)
        setSelectedBox(-1);
    emit boxesChanged();
    emit previewChanged(id);
}

void Project::replaceBox(const BoxItem& b)
{
    const size_t i = indexOf(b.id);
    if (i >= m_boxes.size())
        return;
    const bool moved = !sameGeometry(m_boxes[i].geometry, b.geometry);
    m_boxes[i] = b;
    // The preview keeps its extraction: it is still drawn (faded) where it was computed, and
    // Compute reuses it only if it matches the box's geometry again.
    if (moved)
        markStale(b.id);
    emit boxChanged(b.id);
}

void Project::setSelectedBox(int id)
{
    if (id == m_selected)
        return;
    m_selected = id;
    emit selectionChanged(id);
}

// ---- Previews ----

const BoxPreview* Project::preview(int id) const
{
    const auto it = m_previews.find(id);
    return it == m_previews.end() ? nullptr : &it->second;
}

void Project::setPreview(int id, BoxPreview p)
{
    if (!box(id))
        return;
    m_previews[id] = std::move(p);
    refreshAutoRange();
    emit previewChanged(id);
}

bool Project::isStale(int id) const
{
    const BoxPreview* p = preview(id);
    return !p || p->stale;
}

std::vector<int> Project::staleBoxes(bool visibleOnly) const
{
    std::vector<int> ids;
    for (const BoxItem& b : m_boxes)
        if (isStale(b.id) && (!visibleOnly || b.visible))
            ids.push_back(b.id);
    return ids;
}

void Project::markStale(int id)
{
    BoxPreview& p = m_previews[id];
    if (p.stale && p.extraction == nullptr && p.values.empty())
        return;
    p.stale = true;
    emit previewChanged(id);
}

void Project::markAllStale()
{
    for (auto& [id, p] : m_previews)
        if (!p.stale) {
            p.stale = true;
            emit previewChanged(id);
        }
}

void Project::restoreBoxes(std::vector<BoxItem> boxes, int selected)
{
    m_undo.clear();
    m_previews.clear();
    m_boxes.clear();
    m_selected = -1;
    for (BoxItem& b : boxes) {
        b.id = m_nextId++;
        m_boxes.push_back(b);
    }
    emit boxesChanged();
    for (const BoxItem& b : m_boxes)
        emit previewChanged(b.id);
    setSelectedBox(selected >= 0 && selected < static_cast<int>(m_boxes.size()) ? m_boxes[static_cast<size_t>(selected)].id : -1);
}

// ---- Transfer functions ----

void Project::setTransferFunctions(std::map<QString, TransferFunction> tfs)
{
    m_tf = std::move(tfs);
    if (m_colored >= 0)
        emit transferFunctionChanged(m_colored);
}

TransferFunction Project::transferFunction(int variable) const
{
    const auto it = m_tf.find(variableName(variable));
    return it == m_tf.end() ? TransferFunction{} : it->second;
}

void Project::setTransferFunction(int variable, const TransferFunction& tf)
{
    m_tf[variableName(variable)] = tf;
    refreshAutoRange();
    emit transferFunctionChanged(variable);
}

void Project::refreshAutoRange()
{
    if (m_colored < 0)
        return;
    TransferFunction tf = transferFunction(m_colored);
    if (!tf.autoRange)
        return;
    double lo = std::numeric_limits<double>::max(), hi = -lo;
    for (const auto& [id, p] : m_previews) {
        if (p.variable != m_colored)
            continue;
        for (const float v : p.values)
            if (!std::isnan(v) && (!tf.log || v > 0.0f)) {
                lo = std::min(lo, double(v));
                hi = std::max(hi, double(v));
            }
    }
    if (lo > hi)
        return;
    if (hi == lo)
        hi = lo + 1.0;
    if (tf.min == lo && tf.max == hi)
        return;
    tf.min = lo;
    tf.max = hi;
    m_tf[variableName(m_colored)] = tf;
    emit transferFunctionChanged(m_colored);
}
