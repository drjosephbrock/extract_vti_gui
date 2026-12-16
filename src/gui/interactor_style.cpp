// Copied from solver_set_bcs (src/gui/interactor_style.cpp), 2026-12-12.
#include "gui/interactor_style.h"

#include <vtkCamera.h>
#include <vtkCallbackCommand.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkObjectFactory.h>
#include <vtkPropPicker.h>
#include <vtkRenderWindow.h>
#include <vtkTransform.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>

#include <algorithm>
#include <cmath>

namespace {

// gmsh's virtual trackball (src/graphics/Trackball.cpp, defaults Trackball=1,
// TrackballHyperbolicSheet=1): points are projected onto a sphere of radius 0.8 that blends into
// a hyperbolic sheet away from the centre, and the rotation carries p1 onto p2.
constexpr double kTrackballSize = 0.8;

double projectToSphere(double x, double y)
{
    const double d = std::sqrt(x * x + y * y);
    if (d < kTrackballSize * M_SQRT1_2)
        return std::sqrt(kTrackballSize * kTrackballSize - d * d);
    const double t = kTrackballSize / M_SQRT2;
    return t * t / d; // hyperbola
}

// Axis (view coordinates, unnormalised) and angle in degrees; false for no motion.
bool gmshTrackball(double p1x, double p1y, double p2x, double p2y, double axis[3], double& degrees)
{
    if (p1x == p2x && p1y == p2y)
        return false;
    const double p1[3] = {p1x, p1y, projectToSphere(p1x, p1y)};
    const double p2[3] = {p2x, p2y, projectToSphere(p2x, p2y)};
    vtkMath::Cross(p1, p2, axis);
    const double d[3] = {p1[0] - p2[0], p1[1] - p2[1], p1[2] - p2[2]};
    const double t = std::clamp(vtkMath::Norm(d) / (2.0 * kTrackballSize), -1.0, 1.0);
    degrees = vtkMath::DegreesFromRadians(2.0 * std::asin(t));
    return vtkMath::Norm(axis) > 0.0;
}

} // namespace

vtkStandardNewMacro(IcbmInteractorStyle);

bool IcbmInteractorStyle::pickSurface(vtkRenderer* renderer, int x, int y, double world[3])
{
    // vtkPropPicker renders with vtkHardwareSelector, which switches a gradient background off but
    // not a textured one (the theme's gradient). The textured quad is then drawn as a prop with an
    // id the selector has not set yet: garbage, so "Too many props" errors (seen on Linux) or a hit
    // on empty space with a pivot on the far plane (macOS). Pick without the background.
    const vtkTypeBool textured = renderer->GetTexturedBackground();
    renderer->TexturedBackgroundOff();
    vtkNew<vtkPropPicker> picker;
    const bool hit = picker->Pick(x, y, 0.0, renderer) != 0;
    renderer->SetTexturedBackground(textured);
    if (hit)
        picker->GetPickPosition(world);
    return hit;
}

void IcbmInteractorStyle::OnRightButtonDown()
{
    const int* pos = Interactor->GetEventPosition();
    FindPokedRenderer(pos[0], pos[1]);
    if (!CurrentRenderer)
        return;
    m_hasPivot = pickSurface(CurrentRenderer, pos[0], pos[1], m_pivot);
    GrabFocus(EventCallbackCommand);
    StartRotate();
}

void IcbmInteractorStyle::Rotate()
{
    if (!CurrentRenderer)
        return;
    vtkCamera* camera = CurrentRenderer->GetActiveCamera();

    // Mouse positions in [-1, 1] across the window (VTK's y already points up), as gmsh does.
    const int* pos = Interactor->GetEventPosition();
    const int* last = Interactor->GetLastEventPosition();
    const int* size = CurrentRenderer->GetRenderWindow()->GetSize();
    auto norm = [](int v, int extent) { return (2.0 * v - extent) / extent; };
    double axisView[3], degrees = 0.0;
    if (!gmshTrackball(norm(last[0], size[0]), norm(last[1], size[1]), norm(pos[0], size[0]),
                       norm(pos[1], size[1]), axisView, degrees))
        return;

    // The model turns by +angle about axisView (x right, y up, z toward the viewer); the camera
    // turns the opposite way about the same axis in world space, around the pivot.
    double up[3], dop[3], right[3];
    camera->GetViewUp(up);
    camera->GetDirectionOfProjection(dop);
    const double back[3] = {-dop[0], -dop[1], -dop[2]};
    vtkMath::Cross(up, back, right);
    double axis[3];
    for (int i = 0; i < 3; ++i)
        axis[i] = axisView[0] * right[i] + axisView[1] * up[i] + axisView[2] * back[i];

    double pivot[3];
    if (m_hasPivot)
        std::copy(m_pivot, m_pivot + 3, pivot);
    else
        camera->GetFocalPoint(pivot);

    vtkNew<vtkTransform> t;
    t->PostMultiply();
    t->Translate(-pivot[0], -pivot[1], -pivot[2]);
    t->RotateWXYZ(-degrees, axis);
    t->Translate(pivot);

    double p[3], f[3], newUp[3];
    camera->GetPosition(p);
    camera->GetFocalPoint(f);
    t->TransformPoint(p, p);
    t->TransformPoint(f, f);
    t->TransformVector(up, newUp);
    camera->SetPosition(p);
    camera->SetFocalPoint(f);
    camera->SetViewUp(newUp);
    camera->OrthogonalizeViewUp();

    if (AutoAdjustCameraClippingRange)
        CurrentRenderer->ResetCameraClippingRange();
    if (Interactor->GetLightFollowCamera())
        CurrentRenderer->UpdateLightsGeometryToFollowCamera();
    Interactor->Render();
}

void IcbmInteractorStyle::OnRightButtonUp()
{
    if (State == VTKIS_ROTATE) {
        EndRotate();
        if (Interactor)
            ReleaseFocus();
    }
}

void IcbmInteractorStyle::OnMouseWheelForward() { zoomStep(+1); }
void IcbmInteractorStyle::OnMouseWheelBackward() { zoomStep(-1); }

void IcbmInteractorStyle::zoomStep(int direction)
{
    const int* pos = Interactor->GetEventPosition();
    FindPokedRenderer(pos[0], pos[1]);
    if (!CurrentRenderer)
        return;

    // Shift+wheel is the slow "fine" zoom.
    const double base = Interactor->GetShiftKey() ? 1.02 : 1.1;
    const double factor = std::pow(base, direction);

    vtkCamera* camera = CurrentRenderer->GetActiveCamera();
    if (m_zoomAtCursor) {
        // Move the focal point toward the world point under the cursor by the same fraction
        // the camera dollies, so that point stays fixed on screen.
        double focalDisplay[3];
        double fp[3];
        camera->GetFocalPoint(fp);
        ComputeWorldToDisplay(fp[0], fp[1], fp[2], focalDisplay);
        double cursorWorld[4];
        ComputeDisplayToWorld(pos[0], pos[1], focalDisplay[2], cursorWorld);

        const double t = 1.0 - 1.0 / factor;
        double pos3[3];
        camera->GetPosition(pos3);
        for (int i = 0; i < 3; ++i) {
            const double shift = (cursorWorld[i] - fp[i]) * t;
            fp[i] += shift;
            pos3[i] += shift;
        }
        camera->SetFocalPoint(fp);
        camera->SetPosition(pos3);
    }

    StartDolly();
    Dolly(factor);
    EndDolly();
}
