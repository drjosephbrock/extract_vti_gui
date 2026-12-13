// Copied from ICBM_gui (Coding/agentic_ai_testing/ICBM_gui/src/gui/transform_gizmo.h), 2026-12-12.
#pragma once

#include <vtkNew.h>
#include <vtkSmartPointer.h>

#include <array>

class vtkActor;
class vtkRenderer;

// The move/rotate/resize handles drawn on a selected box (ICBM spec_domain.md; here ADR 0014):
// an arrow per world axis (drag to translate along it), for rotatable boxes a ring per axis (drag
// to rotate about it), and a handle on each face (drag to move that face along its normal, in the
// box's own frame). Drawn in its own renderer layer over the scene, at a constant size on screen.
// Owned by ViewportManager; positions are world coordinates, mouse positions are VTK display
// pixels (origin bottom-left).
class TransformGizmo {
public:
    // Resize parts: the face on the min (-) or max (+) side of the box's local axis.
    enum class Part {
        None, MoveX, MoveY, MoveZ, RotateX, RotateY, RotateZ,
        ResizeXMin, ResizeXMax, ResizeYMin, ResizeYMax, ResizeZMin, ResizeZMax
    };
    static int axisOf(Part part);  // 0, 1, 2 (-1 for None); local axis for resize parts
    static bool isRotation(Part part);
    static bool isResize(Part part);
    static int sideOf(Part part);  // resize parts: -1 (min face) or +1 (max face); else 0

    // The box the gizmo is on: its centre, half extents and local axes (unit vectors, world).
    struct Frame {
        std::array<double, 3> center{};
        std::array<double, 3> half{};
        std::array<std::array<double, 3>, 3> axes{{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}};
    };

    // `scene`: the renderer whose camera it follows; the gizmo adds its own layer-1 renderer.
    explicit TransformGizmo(vtkRenderer* scene);
    ~TransformGizmo();
    TransformGizmo(const TransformGizmo&) = delete;
    TransformGizmo& operator=(const TransformGizmo&) = delete;

    void show(const Frame& frame, bool rotation);
    void hide();
    bool isVisible() const { return m_visible; }
    void setFrame(const Frame& frame);
    // Physical pixels per logical pixel (HiDPI), for the on-screen size and hit distance.
    void setDevicePixelRatio(double ratio) { m_dpr = ratio > 0.0 ? ratio : 1.0; }
    // Resizes to a constant on-screen size; called before every scene render.
    void updateScale();

    Part partAt(double x, double y) const;
    void setHighlight(Part part);

    void beginDrag(Part part, double x, double y);
    // Since beginDrag: the move along the axis in world units, rounded to a power of ten near one
    // pixel; for a face, the same along its outward normal; or the rotation in degrees, rounded to
    // 1° (`coarse`: 15°). 0 if the view makes the drag undefined (axis pointing at the viewer).
    double dragAmount(double x, double y, bool coarse) const;
    Part dragPart() const { return m_dragPart; }

private:
    using Vec = std::array<double, 3>;
    // The mouse ray through display point (x, y): origin and unit direction.
    void ray(double x, double y, Vec& origin, Vec& direction) const;
    Vec toDisplay(const Vec& world) const;
    double worldPerPixel(const Vec& at) const;
    Vec faceCenter(int a, int side) const;
    // Parameter along the line through `origin` with unit direction `e` closest to the mouse ray;
    // false if parallel.
    bool axisParameter(const Vec& e, const Vec& origin, double x, double y, double& t) const;
    // Where the mouse ray meets the plane through `center` normal to axis `a`.
    bool planePoint(int a, const Vec& center, double x, double y, Vec& p) const;
    void applyColors();

    vtkRenderer* m_scene;
    vtkNew<vtkRenderer> m_overlay;
    vtkSmartPointer<vtkActor> m_arrows[3];
    vtkSmartPointer<vtkActor> m_rings[3];
    vtkSmartPointer<vtkActor> m_faces[6]; // axis * 2 + (max side)
    Frame m_frame;
    double m_size = 1.0; // arrow length, world units
    bool m_visible = false;
    bool m_rotation = true;
    Part m_highlight = Part::None;
    Part m_dragPart = Part::None;
    double m_dpr = 1.0;
    Vec m_dragCenter{};    // where the centre (or the dragged face) was at the press; the caller
                           // moves the box while dragging
    Vec m_dragAxis{};      // the line the drag is measured along (unit)
    double m_dragT0 = 0.0; // axis parameter at the press
    Vec m_dragP0{};        // plane point at the press
    double m_dragPixel = 1.0;
};
