// Copied from solver_set_bcs (src/gui/interactor_style.h), 2026-12-12.
#pragma once

#include <vtkInteractorStyleTrackballCamera.h>

// Camera controls from spec_gui_shell.md "Mouse bindings":
//   right-drag = rotate, middle-drag = pan, wheel = zoom, Shift+wheel = fine zoom.
// Left button is reserved for picking/selection (not handled here yet).
class IcbmInteractorStyle : public vtkInteractorStyleTrackballCamera {
public:
    static IcbmInteractorStyle* New();
    vtkTypeMacro(IcbmInteractorStyle, vtkInteractorStyleTrackballCamera);

    void OnLeftButtonDown() override {}
    void OnLeftButtonUp() override {}
    void OnRightButtonDown() override;
    void OnRightButtonUp() override;
    void OnMouseWheelForward() override;
    void OnMouseWheelBackward() override;
    // gmsh-style virtual trackball about the surface point picked at right-button press (the focal
    // point over empty space).
    void Rotate() override;

    // VTK's single-letter keys (f fly-to, p pick, w/s wireframe/surface, e/q quit, ...) are off:
    // the window's own shortcuts are the keys.
    void OnChar() override {}

    void setZoomAtCursor(bool on) { m_zoomAtCursor = on; }

    // The visible surface under display point (x, y), in world coordinates; false over empty space.
    static bool pickSurface(vtkRenderer* renderer, int x, int y, double world[3]);

protected:
    IcbmInteractorStyle() = default;

private:
    void zoomStep(int direction);

    bool m_zoomAtCursor = true;
    bool m_hasPivot = false;
    double m_pivot[3] = {0.0, 0.0, 0.0};
};
