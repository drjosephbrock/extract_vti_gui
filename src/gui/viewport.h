#pragma once

#include "app/project.h"
#include "app/session.h"
#include "gui/preferences.h"
#include "gui/transform_gizmo.h"

#include <QColor>
#include <QObject>
#include <QPoint>
#include <vtkNew.h>
#include <vtkSmartPointer.h>

#include <map>
#include <memory>

class QVTKOpenGLNativeWidget;
class QWidget;
class vtkActor;
class vtkAxesActor;
class vtkGenericOpenGLRenderWindow;
class vtkOrientationMarkerWidget;
class vtkRenderer;
class vtkScalarBarActor;
class vtkVolume;
class IcbmInteractorStyle;

// Owns the VTK scene (ADR 0009): the grid's boundary zones, the boxes' outlines, each box's
// preview (three slices or a volume), the gizmo and a colour legend.
//
// Mouse: right-drag rotates, middle-drag pans, wheel zooms (the sibling apps' bindings). The left
// button drags gizmo handles; a double-click on a box selects it (on empty space: none).
class Viewport : public QObject {
    Q_OBJECT
public:
    explicit Viewport(QWidget* parentWidget);
    ~Viewport() override;

    QVTKOpenGLNativeWidget* widget() const { return m_widget; }
    // The visible surface under a widget position (the right-drag pivot); false over empty space.
    bool surfaceAt(const QPoint& pos, double world[3]) const;

    // ---- Boundary zones ----
    void setBoundary(const us3d::Grid* grid); // null: clear
    using ZoneStyle = ::ZoneStyle;
    void setZoneStyle(int zoneId, const ZoneStyle& style);

    // ---- Boxes and previews ----
    void setBoxes(const std::vector<BoxItem>& boxes, int selected);
    // Box outlines on or off (all boxes; previews are unaffected, MainWindow hides the gizmo).
    void setOutlinesVisible(bool on);
    bool outlinesVisible() const { return m_showOutlines; }
    bool outlineShown(int id) const; // that box's outline is drawn
    // Rebuilds a box's preview from `preview` (null or empty: none) drawn as box.mode says.
    void setPreview(const BoxItem& box, const BoxPreview* preview, const TransferFunction& tf);
    void removePreview(int id);
    // Restyles every preview and the legend for the coloured variable.
    void setTransferFunction(const TransferFunction& tf, const QString& variable);

    // ---- Gizmo (on the selected box) ----
    void showGizmo(const ExtractionBox& box);
    void hideGizmo();
    bool gizmoVisible() const { return m_gizmo->isVisible(); }
    bool isDragging() const { return m_gizmoDragging; }
    bool cancelDrag(); // Esc during a drag; true if one was cancelled

public slots:
    void fitAll();
    void resetCamera(); // isometric, +Z up, fitted
    void setPerspective(bool on); // keeps what's in view
    void viewAlong(int axis, int sign); // look along +/- a world axis, fitted
    // Snaps the view direction and view-up to the nearest world axes, keeping the focal point
    // and distance (copied from solver_set_bcs).
    void alignToClosestAxis();
    CameraState camera() const;
    void setCamera(const CameraState& camera);
    // A gradient from `first` to `second` in `style` (L3Dv2's, drawn as a texture; equal colours
    // make it plain). Overlay text and the axes' labels turn light on dark backgrounds.
    void setBackground(GradientStyle style, const QColor& first, const QColor& second);
    // Outline colours of the box under the cursor and the selected box (Preferences).
    void setHighlightColors(const QColor& hovered, const QColor& selected);
    void render();

signals:
    void boxPicked(int id); // double-click: the box under the cursor, -1 on empty space
    void gizmoDragStarted();
    void gizmoDragged(TransformGizmo::Part part, double amount, bool coarse);
    void gizmoDragFinished(bool cancelled);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Preview {
        vtkSmartPointer<vtkActor> slices[3];
        vtkSmartPointer<vtkVolume> volume;
        double unitLength = 1.0; // box diagonal / 50, for the volume's opacity unit distance
        bool stale = false;
    };
    std::array<double, 2> toDisplay(const QPoint& pos) const;
    int boxAt(const QPoint& pos) const;
    void setHoveredBox(int id);
    void updateOutlineColors();
    void styleSlice(vtkActor* actor, bool stale);
    void styleVolume(Preview& p);

    QVTKOpenGLNativeWidget* m_widget = nullptr;
    vtkNew<vtkGenericOpenGLRenderWindow> m_renderWindow;
    vtkNew<vtkRenderer> m_renderer;
    vtkSmartPointer<IcbmInteractorStyle> m_style;
    vtkNew<vtkOrientationMarkerWidget> m_axesWidget;
    vtkNew<vtkScalarBarActor> m_scalarBar;
    vtkNew<vtkAxesActor> m_axes;
    bool m_showOutlines = true;
    std::unique_ptr<TransformGizmo> m_gizmo;

    std::map<int, vtkSmartPointer<vtkActor>> m_zones;    // by zone id
    std::map<int, vtkSmartPointer<vtkActor>> m_outlines; // by box id
    std::map<int, QColor> m_boxColors;
    std::vector<BoxItem> m_boxes;
    int m_selected = -1, m_hovered = -1;
    QColor m_selectedColor{255, 255, 0}, m_hoveredColor{0, 210, 255};
    std::map<int, Preview> m_previews;
    TransferFunction m_tf;

    bool m_gizmoDragging = false;
};
