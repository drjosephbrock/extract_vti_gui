// Copied from ICBM_gui (Coding/agentic_ai_testing/ICBM_gui/src/gui/transform_gizmo.cpp), 2026-12-12.
#include "gui/transform_gizmo.h"

#include <vtkActor.h>
#include <vtkArrowSource.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkSphereSource.h>
#include <vtkTransform.h>
#include <vtkTransformFilter.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace {

constexpr double kScreenLength = 90.0; // arrow length on screen, logical pixels
constexpr double kRingRadius = 0.75;   // of the arrow length
constexpr double kHitPixels = 8.0;
constexpr double kFacePixels = 6.0;    // face handle radius on screen, logical pixels
constexpr int kRingSegments = 72;
// ICBM's axis colours (X red, Y green, Z blue, as on the axis triad) and the hover colour. Face
// handles use the colour of their local axis.
constexpr double kAxisColors[3][3] = {{0.86, 0.2, 0.2}, {0.2, 0.7, 0.25}, {0.2, 0.4, 0.9}};
constexpr double kHighlight[3] = {1.0, 0.84, 0.0};

using Vec = std::array<double, 3>;

double dot(const Vec& a, const Vec& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec cross(const Vec& a, const Vec& b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Vec sub(const Vec& a, const Vec& b)
{
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Vec add(const Vec& a, const Vec& b, double s = 1.0)
{
    return {a[0] + s * b[0], a[1] + s * b[1], a[2] + s * b[2]};
}

Vec unit(int axis)
{
    Vec e{0.0, 0.0, 0.0};
    e[static_cast<std::size_t>(axis)] = 1.0;
    return e;
}

// Distance from p to segment ab, in 2D (z ignored).
double segmentDistance(const Vec& p, const Vec& a, const Vec& b)
{
    const double dx = b[0] - a[0], dy = b[1] - a[1];
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(p[0] - (a[0] + t * dx), p[1] - (a[1] + t * dy));
}

// A unit circle about axis `axis`, as one closed polyline.
vtkSmartPointer<vtkPolyData> ring(int axis)
{
    vtkNew<vtkPoints> points;
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    for (int i = 0; i < kRingSegments; ++i) {
        const double a = 2.0 * std::numbers::pi * i / kRingSegments;
        double p[3] = {0.0, 0.0, 0.0};
        p[u] = kRingRadius * std::cos(a);
        p[v] = kRingRadius * std::sin(a);
        points->InsertNextPoint(p);
    }
    // ImportLegacyFormat avoids vtkCellArray's inline inserters (CLAUDE.md, MSYS2 VTK).
    std::vector<vtkIdType> legacy{kRingSegments + 1};
    for (int i = 0; i <= kRingSegments; ++i)
        legacy.push_back(i % kRingSegments);
    vtkNew<vtkCellArray> lines;
    lines->ImportLegacyFormat(legacy.data(), static_cast<vtkIdType>(legacy.size()));
    auto data = vtkSmartPointer<vtkPolyData>::New();
    data->SetPoints(points);
    data->SetLines(lines);
    return data;
}

} // namespace

int TransformGizmo::axisOf(Part part)
{
    switch (part) {
    case Part::MoveX: case Part::RotateX: case Part::ResizeXMin: case Part::ResizeXMax: return 0;
    case Part::MoveY: case Part::RotateY: case Part::ResizeYMin: case Part::ResizeYMax: return 1;
    case Part::MoveZ: case Part::RotateZ: case Part::ResizeZMin: case Part::ResizeZMax: return 2;
    case Part::None: break;
    }
    return -1;
}

bool TransformGizmo::isRotation(Part part)
{
    return part == Part::RotateX || part == Part::RotateY || part == Part::RotateZ;
}

bool TransformGizmo::isResize(Part part)
{
    return part >= Part::ResizeXMin && part <= Part::ResizeZMax;
}

int TransformGizmo::sideOf(Part part)
{
    if (!isResize(part))
        return 0;
    return (static_cast<int>(part) - static_cast<int>(Part::ResizeXMin)) % 2 ? 1 : -1;
}

TransformGizmo::TransformGizmo(vtkRenderer* scene)
    : m_scene(scene)
{
    // Layer 1, sharing the scene's camera, drawn over everything.
    m_overlay->SetLayer(1);
    m_overlay->SetActiveCamera(scene->GetActiveCamera());
    m_overlay->InteractiveOff();
    if (vtkRenderWindow* window = scene->GetRenderWindow()) {
        window->SetNumberOfLayers(std::max(2, window->GetNumberOfLayers()));
        window->AddRenderer(m_overlay);
    }

    for (int a = 0; a < 3; ++a) {
        // vtkArrowSource points along +X with length 1; turn it onto axis a.
        vtkNew<vtkArrowSource> arrow;
        arrow->SetTipLength(0.25);
        arrow->SetTipRadius(0.07);
        arrow->SetShaftRadius(0.02);
        arrow->SetTipResolution(24);
        arrow->SetShaftResolution(12);
        vtkNew<vtkTransform> turn;
        if (a == 1)
            turn->RotateZ(90.0);
        else if (a == 2)
            turn->RotateY(-90.0);
        vtkNew<vtkTransformFilter> turned;
        turned->SetTransform(turn);
        turned->SetInputConnection(arrow->GetOutputPort());
        vtkNew<vtkPolyDataMapper> arrowMapper;
        arrowMapper->SetInputConnection(turned->GetOutputPort());
        m_arrows[a] = vtkSmartPointer<vtkActor>::New();
        m_arrows[a]->SetMapper(arrowMapper);
        m_arrows[a]->PickableOff();
        m_overlay->AddActor(m_arrows[a]);

        vtkNew<vtkPolyDataMapper> ringMapper;
        ringMapper->SetInputData(ring(a));
        m_rings[a] = vtkSmartPointer<vtkActor>::New();
        m_rings[a]->SetMapper(ringMapper);
        m_rings[a]->GetProperty()->SetLineWidth(3.0f);
        m_rings[a]->GetProperty()->LightingOff();
        m_rings[a]->PickableOff();
        m_overlay->AddActor(m_rings[a]);
    }
    // Face handles: unit spheres, scaled to kFacePixels on screen in updateScale().
    vtkNew<vtkSphereSource> sphere;
    sphere->SetRadius(1.0);
    sphere->SetThetaResolution(16);
    sphere->SetPhiResolution(12);
    for (vtkSmartPointer<vtkActor>& face : m_faces) {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(sphere->GetOutputPort());
        face = vtkSmartPointer<vtkActor>::New();
        face->SetMapper(mapper);
        face->PickableOff();
        m_overlay->AddActor(face);
    }
    applyColors();
    hide();
}

TransformGizmo::~TransformGizmo()
{
    if (vtkRenderWindow* window = m_scene->GetRenderWindow())
        window->RemoveRenderer(m_overlay);
}

void TransformGizmo::show(const Frame& frame, bool rotation)
{
    m_visible = true;
    m_rotation = rotation;
    for (int a = 0; a < 3; ++a) {
        m_arrows[a]->SetVisibility(true);
        m_rings[a]->SetVisibility(rotation);
    }
    for (vtkActor* face : m_faces)
        face->SetVisibility(true);
    setFrame(frame);
}

void TransformGizmo::hide()
{
    m_visible = false;
    m_dragPart = Part::None;
    m_highlight = Part::None;
    for (int a = 0; a < 3; ++a) {
        m_arrows[a]->SetVisibility(false);
        m_rings[a]->SetVisibility(false);
    }
    for (vtkActor* face : m_faces)
        face->SetVisibility(false);
    applyColors();
}

void TransformGizmo::setFrame(const Frame& frame)
{
    m_frame = frame;
    updateScale();
}

TransformGizmo::Vec TransformGizmo::faceCenter(int a, int side) const
{
    const auto i = static_cast<std::size_t>(a);
    return add(m_frame.center, m_frame.axes[i], side * m_frame.half[i]);
}

double TransformGizmo::worldPerPixel(const Vec& at) const
{
    vtkRenderWindow* window = m_scene->GetRenderWindow();
    const int* size = window ? window->GetSize() : nullptr;
    const double height = size && size[1] > 0 ? size[1] : 1.0;
    vtkCamera* camera = m_scene->GetActiveCamera();
    if (camera->GetParallelProjection())
        return 2.0 * camera->GetParallelScale() / height;
    double position[3], direction[3];
    camera->GetPosition(position);
    camera->GetDirectionOfProjection(direction);
    const double depth = dot(sub(at, {position[0], position[1], position[2]}), {direction[0], direction[1], direction[2]});
    return 2.0 * std::max(depth, 1e-12) * std::tan(camera->GetViewAngle() * std::numbers::pi / 360.0) / height;
}

void TransformGizmo::updateScale()
{
    if (!m_visible)
        return;
    // Display pixels are physical; the gizmo's size is in logical pixels.
    m_size = kScreenLength * m_dpr * worldPerPixel(m_frame.center);
    for (int a = 0; a < 3; ++a) {
        for (vtkActor* actor : {m_arrows[a].Get(), m_rings[a].Get()}) {
            actor->SetPosition(m_frame.center.data());
            actor->SetScale(m_size);
        }
        for (int side : {-1, 1}) {
            vtkActor* face = m_faces[a * 2 + (side > 0)];
            const Vec p = faceCenter(a, side);
            face->SetPosition(p[0], p[1], p[2]);
            face->SetScale(kFacePixels * m_dpr * worldPerPixel(p));
        }
    }
    // No ResetCameraClippingRange here: the camera is shared, and fitting its range to the gizmo
    // would clip the scene. The gizmo sits on a box, inside the scene's range.
}

void TransformGizmo::ray(double x, double y, Vec& origin, Vec& direction) const
{
    Vec ends[2];
    for (int i = 0; i < 2; ++i) {
        m_scene->SetDisplayPoint(x, y, i);
        m_scene->DisplayToWorld();
        double w[4];
        m_scene->GetWorldPoint(w);
        ends[i] = {w[0] / w[3], w[1] / w[3], w[2] / w[3]};
    }
    origin = ends[0];
    direction = sub(ends[1], ends[0]);
    const double len = std::sqrt(dot(direction, direction));
    for (double& d : direction)
        d /= len > 0.0 ? len : 1.0;
}

TransformGizmo::Vec TransformGizmo::toDisplay(const Vec& world) const
{
    m_scene->SetWorldPoint(world[0], world[1], world[2], 1.0);
    m_scene->WorldToDisplay();
    double d[3];
    m_scene->GetDisplayPoint(d);
    return {d[0], d[1], d[2]};
}

TransformGizmo::Part TransformGizmo::partAt(double x, double y) const
{
    if (!m_visible)
        return Part::None;
    const double dpr = m_dpr;
    const Vec mouse{x, y, 0.0};
    // Face handles first: they are small and may sit on an arrow or ring.
    Part best = Part::None;
    double bestDistance = (kFacePixels + 3.0) * dpr;
    for (int i = 0; i < 6; ++i) {
        const Vec p = toDisplay(faceCenter(i / 2, i % 2 ? 1 : -1));
        if (const double d = std::hypot(p[0] - x, p[1] - y); d < bestDistance) {
            bestDistance = d;
            best = static_cast<Part>(static_cast<int>(Part::ResizeXMin) + i);
        }
    }
    if (best != Part::None)
        return best;
    const Vec c = toDisplay(m_frame.center);
    bestDistance = kHitPixels * dpr;
    for (int a = 0; a < 3; ++a) {
        Vec tip = m_frame.center;
        tip[static_cast<std::size_t>(a)] += m_size;
        // The innermost fifth is left out: there all three arrows meet.
        const Vec t = toDisplay(tip);
        const Vec start{c[0] + 0.2 * (t[0] - c[0]), c[1] + 0.2 * (t[1] - c[1]), 0.0};
        if (const double d = segmentDistance(mouse, start, t); d < bestDistance) {
            bestDistance = d;
            best = static_cast<Part>(static_cast<int>(Part::MoveX) + a);
        }
        if (!m_rotation)
            continue;
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        Vec previous{};
        for (int i = 0; i <= kRingSegments; ++i) {
            const double angle = 2.0 * std::numbers::pi * i / kRingSegments;
            Vec p = m_frame.center;
            p[static_cast<std::size_t>(u)] += kRingRadius * m_size * std::cos(angle);
            p[static_cast<std::size_t>(v)] += kRingRadius * m_size * std::sin(angle);
            const Vec q = toDisplay(p);
            if (i > 0) {
                if (const double d = segmentDistance(mouse, previous, q); d < bestDistance) {
                    bestDistance = d;
                    best = static_cast<Part>(static_cast<int>(Part::RotateX) + a);
                }
            }
            previous = q;
        }
    }
    return best;
}

void TransformGizmo::setHighlight(Part part)
{
    if (part == m_highlight)
        return;
    m_highlight = part;
    applyColors();
}

void TransformGizmo::applyColors()
{
    for (int a = 0; a < 3; ++a) {
        const bool move = m_highlight == static_cast<Part>(static_cast<int>(Part::MoveX) + a);
        const bool rotate = m_highlight == static_cast<Part>(static_cast<int>(Part::RotateX) + a);
        const double* arrow = move ? kHighlight : kAxisColors[a];
        const double* ringColor = rotate ? kHighlight : kAxisColors[a];
        m_arrows[a]->GetProperty()->SetColor(arrow[0], arrow[1], arrow[2]);
        m_rings[a]->GetProperty()->SetColor(ringColor[0], ringColor[1], ringColor[2]);
    }
    for (int i = 0; i < 6; ++i) {
        const bool lit = m_highlight == static_cast<Part>(static_cast<int>(Part::ResizeXMin) + i);
        const double* color = lit ? kHighlight : kAxisColors[i / 2];
        m_faces[i]->GetProperty()->SetColor(color[0], color[1], color[2]);
    }
}

bool TransformGizmo::axisParameter(const Vec& e, const Vec& origin, double x, double y, double& t) const
{
    Vec o, d;
    ray(x, y, o, d);
    const Vec w = sub(origin, o);
    const double b = dot(e, d);
    const double denom = 1.0 - b * b; // |e| = |d| = 1
    if (denom < 1e-6)
        return false;
    t = (b * dot(d, w) - dot(e, w)) / denom;
    return true;
}

bool TransformGizmo::planePoint(int a, const Vec& center, double x, double y, Vec& p) const
{
    Vec o, d;
    ray(x, y, o, d);
    const Vec e = unit(a);
    const double den = dot(e, d);
    if (std::abs(den) < 1e-9)
        return false;
    const double s = dot(e, sub(center, o)) / den;
    p = {o[0] + s * d[0], o[1] + s * d[1], o[2] + s * d[2]};
    return true;
}

void TransformGizmo::beginDrag(Part part, double x, double y)
{
    m_dragPart = part;
    const int a = axisOf(part);
    if (isResize(part)) {
        // Along the face's outward normal, through the face centre.
        m_dragCenter = faceCenter(a, sideOf(part));
        m_dragAxis = m_frame.axes[static_cast<std::size_t>(a)];
        for (double& v : m_dragAxis)
            v *= sideOf(part);
    } else {
        m_dragCenter = m_frame.center;
        m_dragAxis = unit(a);
    }
    m_dragPixel = worldPerPixel(m_dragCenter);
    if (isRotation(part)) {
        if (!planePoint(a, m_dragCenter, x, y, m_dragP0))
            m_dragPart = Part::None;
    } else if (!axisParameter(m_dragAxis, m_dragCenter, x, y, m_dragT0)) {
        m_dragPart = Part::None;
    }
    setHighlight(m_dragPart);
}

double TransformGizmo::dragAmount(double x, double y, bool coarse) const
{
    const int a = axisOf(m_dragPart);
    if (a < 0)
        return 0.0;
    if (isRotation(m_dragPart)) {
        Vec p;
        if (!planePoint(a, m_dragCenter, x, y, p))
            return 0.0;
        const Vec v0 = sub(m_dragP0, m_dragCenter), v1 = sub(p, m_dragCenter);
        const double degrees = std::atan2(dot(cross(v0, v1), unit(a)), dot(v0, v1)) * 180.0 / std::numbers::pi;
        const double step = coarse ? 15.0 : 1.0;
        return std::round(degrees / step) * step;
    }
    double t = 0.0;
    if (!axisParameter(m_dragAxis, m_dragCenter, x, y, t))
        return 0.0;
    const double step = std::pow(10.0, std::floor(std::log10(m_dragPixel)));
    return std::round((t - m_dragT0) / step) * step;
}
