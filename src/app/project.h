#pragma once

#include "core/extraction.h"
#include "us3d/us3d_data.h"
#include "us3d/us3d_grid.h"

#include <QColor>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QUndoStack>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <vector>

// The session's state (CONTEXT.md), without any VTK: the grid, the datafile and run, the boxes,
// their previews, the transfer functions and export settings. Views follow it through signals.
// Box edits go through the undo stack (ADR 0011); everything else is direct.

enum class DisplayMode { Slices, Volume }; // ADR 0009

struct BoxItem {
    int id = 0; // stable for the session
    QString name;
    ExtractionBox geometry;
    QColor color;
    bool visible = true; // false hides everything: outline, gizmo and preview
    bool outline = true; // false hides only the outline and gizmo; the preview stays
    DisplayMode mode = DisplayMode::Slices;
    std::array<double, 3> slices{0.5, 0.5, 0.5}; // each slice plane's position along its local axis, 0..1
};

bool sameGeometry(const ExtractionBox& a, const ExtractionBox& b);

// A variable's colour map, range and opacity curve (ADR 0009).
struct TransferFunction {
    QString preset = QStringLiteral("Cool to Warm");
    bool autoRange = true;
    double min = 0.0, max = 1.0; // the range in use (set from the data while autoRange)
    bool log = false;
    std::vector<QPointF> opacity{{0.0, 0.0}, {1.0, 0.6}}; // x: 0..1 across the range, y: opacity
    double opacityScale = 1.0; // multiplies the opacity per unit length (higher = denser)
};

// How a boundary zone is drawn (ADR 0009).
struct ZoneStyle {
    bool visible = true;
    double opacity = 1.0;
    QColor color;
};

// What Compute produced for a box (ADR 0008).
struct BoxPreview {
    std::shared_ptr<const Extraction> extraction; // at the preview voxel size
    std::vector<float> values;                     // the coloured variable per preview voxel; NaN = no value
    int variable = -1;
    bool stale = true;
};

class Project : public QObject {
    Q_OBJECT
public:
    explicit Project(QObject* parent = nullptr);
    ~Project() override;

    // ---- Grid and datafile (loaded off the GUI thread, installed here) ----
    struct LoadedGrid {
        QString path;
        std::shared_ptr<const us3d::Grid> grid;
        std::shared_ptr<const OutsideTest> outside;
    };
    void setGrid(LoadedGrid grid); // clears boxes, datafile and undo history
    const us3d::Grid* grid() const { return m_grid.grid.get(); }
    std::shared_ptr<const us3d::Grid> sharedGrid() const { return m_grid.grid; }
    std::shared_ptr<const OutsideTest> outside() const { return m_grid.outside; }
    const QString& gridPath() const { return m_grid.path; }

    void setDatafile(std::shared_ptr<const us3d::DataFile> data); // throws if it doesn't match the grid
    const us3d::DataFile* datafile() const { return m_data.get(); }
    std::shared_ptr<const us3d::DataFile> sharedDatafile() const { return m_data; }
    const QString& run() const { return m_run; }
    void setRun(const QString& run);
    int coloredVariable() const { return m_colored; }
    void setColoredVariable(int variable);
    QString variableName(int variable) const;

    // ---- Boxes ----
    const std::vector<BoxItem>& boxes() const { return m_boxes; }
    const BoxItem* box(int id) const;
    int newBoxId() { return m_nextId++; }
    QString nextBoxName() const; // "Box N"
    QColor nextBoxColor() const;

    // Undoable edits, one undo step each.
    void addBox(const BoxItem& box);
    void editBox(const BoxItem& after, const QString& text);
    void deleteBox(int id);
    QUndoStack* undoStack() { return &m_undo; }

    // Live change without an undo step (a drag in progress). The drag's end calls
    // finishLiveEdit with the box as it was at the press: one undo step for the whole drag.
    void previewEdit(const BoxItem& box);
    void finishLiveEdit(const BoxItem& before, const QString& text);

    int selectedBox() const { return m_selected; }
    void setSelectedBox(int id);

    // ---- Previews ----
    const BoxPreview* preview(int id) const;
    void setPreview(int id, BoxPreview preview);
    bool isStale(int id) const;
    std::vector<int> staleBoxes(bool visibleOnly) const;

    // Replaces every box without an undo step (opening a session): new ids, no previews, the
    // undo history cleared. `selected`: index into `boxes`, or -1.
    void restoreBoxes(std::vector<BoxItem> boxes, int selected);

    // ---- Transfer functions, per variable name ----
    const std::map<QString, TransferFunction>& transferFunctions() const { return m_tf; }
    void setTransferFunctions(std::map<QString, TransferFunction> tfs);
    TransferFunction transferFunction(int variable) const;
    void setTransferFunction(int variable, const TransferFunction& tf);
    // While a variable's range is automatic: the range of its values over all current previews.
    void refreshAutoRange();

    // ---- Export settings (ADR 0005, 0010) ----
    struct ExportSettings {
        QString folder;
        QString pattern = QStringLiteral("{box}_{data}_{run}.vti");
        std::vector<int> variables; // empty = all
        bool float64 = false;
        bool velocity = true;
    };
    ExportSettings exportSettings;

    // Used by the undo commands only.
    void insertBoxAt(size_t index, const BoxItem& box);
    void removeBoxById(int id);
    void replaceBox(const BoxItem& box);
    size_t indexOf(int id) const;

signals:
    void gridChanged();
    void datafileChanged();
    void runChanged();
    void coloredVariableChanged();
    void boxesChanged();       // added, removed or reordered
    void boxChanged(int id);   // one box's properties
    void selectionChanged(int id);
    void previewChanged(int id); // preview replaced or its stale flag changed
    void transferFunctionChanged(int variable);

private:
    void markStale(int id);
    void markAllStale();

    LoadedGrid m_grid;
    std::shared_ptr<const us3d::DataFile> m_data;
    QString m_run;
    int m_colored = -1;
    std::vector<BoxItem> m_boxes;
    int m_nextId = 1;
    int m_selected = -1;
    std::map<int, BoxPreview> m_previews;
    std::map<QString, TransferFunction> m_tf;
    QUndoStack m_undo;
};
