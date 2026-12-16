#include "gui/viewport.h"

#include "app/colormaps.h"
#include "gui/interactor_style.h"

#include <QMouseEvent>
#include <QVTKOpenGLNativeWidget.h>
#include <vtkActor.h>
#include <vtkAxesActor.h>
#include <vtkCaptionActor2D.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkColorTransferFunction.h>
#include <vtkFloatArray.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkLightKit.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPiecewiseFunction.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkTextProperty.h>
#include <vtkTexture.h>
#include <vtkUnsignedCharArray.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace {

// Background image for a gradient style (from L3Dv2's ViewportManager). VTK only draws
// horizontal/vertical/radial gradients, so every style is a texture stretched over the viewport.
vtkSmartPointer<vtkTexture> gradientTexture(GradientStyle style, const QColor& first, const QColor& second)
{
    constexpr int n = 64;
    vtkNew<vtkImageData> image;
    image->SetDimensions(n, n, 1);
    image->AllocateScalars(VTK_UNSIGNED_CHAR, 3);
    auto* pixel = static_cast<unsigned char*>(image->GetScalarPointer());
    for (int j = 0; j < n; ++j) { // row 0 is the bottom of the viewport
        for (int i = 0; i < n; ++i) {
            const double u = (i + 0.5) / n;       // 0 left .. 1 right
            const double w = 1.0 - (j + 0.5) / n; // 0 top .. 1 bottom
            auto fromCorner = [&](double cu, double cw) { return std::hypot(u - cu, w - cw) / std::sqrt(2.0); };
            double t = w;
            switch (style) {
            case GradientStyle::Vertical: t = w; break;
            case GradientStyle::Horizontal: t = u; break;
            case GradientStyle::DiagonalDown: t = (u + w) / 2; break;
            case GradientStyle::DiagonalUp: t = (u + 1 - w) / 2; break;
            case GradientStyle::TopLeft: t = fromCorner(0, 0); break;
            case GradientStyle::TopRight: t = fromCorner(1, 0); break;
            case GradientStyle::BottomLeft: t = fromCorner(0, 1); break;
            case GradientStyle::BottomRight: t = fromCorner(1, 1); break;
            }
            *pixel++ = static_cast<unsigned char>(std::lround(first.red() + t * (second.red() - first.red())));
            *pixel++ = static_cast<unsigned char>(std::lround(first.green() + t * (second.green() - first.green())));
            *pixel++ = static_cast<unsigned char>(std::lround(first.blue() + t * (second.blue() - first.blue())));
        }
    }
    auto texture = vtkSmartPointer<vtkTexture>::New();
    texture->SetInputData(image);
    texture->InterpolateOn();
    texture->RepeatOff();
    texture->EdgeClampOn();
    return texture;
}

using Vec3 = ExtractionBox::Vec3;

// World position of box-local coordinates (lengths along the box's axes from its min corner).
Vec3 toWorld(const ExtractionBox& box, const Quaternion::Matrix3& r, const Vec3& o, double u, double v, double w)
{
    (void)box;
    return {o[0] + r[0][0] * u + r[0][1] * v + r[0][2] * w, o[1] + r[1][0] * u + r[1][1] * v + r[1][2] * w,
            o[2] + r[2][0] * u + r[2][1] * v + r[2][2] * w};
}

vtkSmartPointer<vtkPolyData> outlineOf(const ExtractionBox& box)
{
    const Quaternion::Matrix3 r = box.axes();
    const Vec3 o = box.origin(), s = box.size();
    vtkNew<vtkPoints> points;
    for (int k = 0; k < 8; ++k) {
        const Vec3 p = toWorld(box, r, o, (k & 1) * s[0], ((k >> 1) & 1) * s[1], ((k >> 2) & 1) * s[2]);
        points->InsertNextPoint(p.data());
    }
    vtkNew<vtkCellArray> lines;
    const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& e : edges) {
        const vtkIdType ids[2] = {e[0], e[1]};
        lines->InsertNextCell(2, ids);
    }
    auto poly = vtkSmartPointer<vtkPolyData>::New();
    poly->SetPoints(points);
    poly->SetLines(lines);
    return poly;
}

// A slice through the preview voxels: the layer of voxels at `layer` along local axis `axis`, as
// one quad per voxel with its value. Voxels without a value are left out.
vtkSmartPointer<vtkPolyData> sliceOf(const ExtractionBox& box, const std::vector<float>& values, int axis, int64_t layer)
{
    const int a = axis, u = (axis + 1) % 3, v = (axis + 2) % 3;
    const int64_t nu = box.voxels[u], nv = box.voxels[v];
    const double h = box.voxelSize, t = (static_cast<double>(layer) + 0.5) * h;
    const Quaternion::Matrix3 r = box.axes();
    const Vec3 o = box.origin();
    vtkNew<vtkPoints> points;
    points->SetNumberOfPoints((nu + 1) * (nv + 1));
    for (int64_t j = 0; j <= nv; ++j)
        for (int64_t i = 0; i <= nu; ++i) {
            double local[3];
            local[a] = t;
            local[u] = static_cast<double>(i) * h;
            local[v] = static_cast<double>(j) * h;
            const Vec3 p = toWorld(box, r, o, local[0], local[1], local[2]);
            points->SetPoint(i + (nu + 1) * j, p.data());
        }
    vtkNew<vtkCellArray> quads;
    vtkNew<vtkFloatArray> scalars;
    scalars->SetName("value");
    for (int64_t j = 0; j < nv; ++j)
        for (int64_t i = 0; i < nu; ++i) {
            int64_t ijk[3];
            ijk[a] = layer;
            ijk[u] = i;
            ijk[v] = j;
            const float value = values[static_cast<size_t>(ijk[0] + box.voxels[0] * (ijk[1] + box.voxels[1] * ijk[2]))];
            if (std::isnan(value))
                continue;
            const vtkIdType ids[4] = {i + (nu + 1) * j, i + 1 + (nu + 1) * j, i + 1 + (nu + 1) * (j + 1), i + (nu + 1) * (j + 1)};
            quads->InsertNextCell(4, ids);
            scalars->InsertNextValue(value);
        }
    auto poly = vtkSmartPointer<vtkPolyData>::New();
    poly->SetPoints(points);
    poly->SetPolys(quads);
    poly->GetCellData()->SetScalars(scalars);
    return poly;
}

// Where x in 0..1 of the transfer function's range lands in data values.
double valueAt(const TransferFunction& tf, double x)
{
    if (tf.log && tf.min > 0.0 && tf.max > tf.min)
        return tf.min * std::pow(tf.max / tf.min, x);
    return tf.min + x * (tf.max - tf.min);
}

vtkSmartPointer<vtkColorTransferFunction> colorsOf(const TransferFunction& tf)
{
    auto ctf = vtkSmartPointer<vtkColorTransferFunction>::New();
    if (colormaps::isDiverging(tf.preset))
        ctf->SetColorSpaceToDiverging();
    for (const colormaps::Stop& s : colormaps::stops(tf.preset))
        ctf->AddRGBPoint(valueAt(tf, s.x), s.r, s.g, s.b);
    if (tf.log && tf.min > 0.0)
        ctf->SetScale(VTK_CTF_LOG10);
    ctf->SetNanColor(0.5, 0.5, 0.5);
    return ctf;
}

} // namespace

Viewport::Viewport(QWidget* parentWidget)
    : QObject(parentWidget)
    , m_widget(new QVTKOpenGLNativeWidget(parentWidget))
    , m_style(vtkSmartPointer<IcbmInteractorStyle>::New())
{
    m_widget->setRenderWindow(m_renderWindow);
    // VTK writes trackpad finger positions into the same event slot as the cursor, so touch updates
    // interleave with mouse moves and the camera jitters (solver_set_bcs docs/vtk-qt-trackpad-...).
    m_widget->setEnableTouchEventProcessing(false);
    m_renderWindow->AddRenderer(m_renderer);
    m_renderWindow->SetAlphaBitPlanes(1);
    m_renderer->SetUseDepthPeeling(1); // translucent zones and slices
    m_renderer->SetMaximumNumberOfPeels(8);


    vtkNew<vtkLightKit> lights;
    lights->SetKeyLightIntensity(0.8);
    lights->SetKeyToFillRatio(2.0);
    lights->SetKeyToHeadRatio(1.6);
    lights->AddLightsToRenderer(m_renderer);
    vtkMapper::SetResolveCoincidentTopologyToPolygonOffset();

    vtkRenderWindowInteractor* interactor = m_renderWindow->GetInteractor();
    interactor->SetInteractorStyle(m_style);

    m_axesWidget->SetOrientationMarker(m_axes);
    m_axesWidget->SetInteractor(interactor);
    m_axesWidget->SetViewport(0.0, 0.0, 0.12, 0.18);
    m_axesWidget->SetEnabled(1);
    m_axesWidget->InteractiveOff();

    m_scalarBar->SetOrientationToVertical();
    m_scalarBar->SetPosition(0.86, 0.1);
    m_scalarBar->SetWidth(0.08);
    m_scalarBar->SetHeight(0.6);
    m_scalarBar->SetNumberOfLabels(5);
    m_scalarBar->SetLabelFormat("%.4g");
    m_scalarBar->UnconstrainedFontSizeOn(); // fixed point sizes (the render window's DPI handles HiDPI)
    m_scalarBar->GetTitleTextProperty()->SetFontSize(14);
    m_scalarBar->GetLabelTextProperty()->SetFontSize(11);
    m_scalarBar->GetTitleTextProperty()->ItalicOff();
    m_scalarBar->GetLabelTextProperty()->ItalicOff();
    m_scalarBar->GetTitleTextProperty()->SetColor(0.1, 0.1, 0.1);
    m_scalarBar->GetLabelTextProperty()->SetColor(0.1, 0.1, 0.1);
    m_scalarBar->GetTitleTextProperty()->ShadowOff();
    m_scalarBar->GetLabelTextProperty()->ShadowOff();
    m_scalarBar->VisibilityOff();
    m_renderer->AddViewProp(m_scalarBar);

    m_widget->setMouseTracking(true);
    m_widget->installEventFilter(this);

    // The gizmo keeps its on-screen size: rescale it before every render (camera moves included).
    m_gizmo = std::make_unique<TransformGizmo>(m_renderer);
    vtkNew<vtkCallbackCommand> rescale;
    rescale->SetClientData(m_gizmo.get());
    rescale->SetCallback([](vtkObject*, unsigned long, void* gizmo, void*) {
        static_cast<TransformGizmo*>(gizmo)->updateScale();
    });
    m_renderer->AddObserver(vtkCommand::StartEvent, rescale);

    const Preferences defaults;
    setBackground(defaults.gradient, defaults.background1, defaults.background2);
    m_renderer->GetActiveCamera()->ParallelProjectionOn();
    resetCamera();
}

Viewport::~Viewport() = default;

// ---------------------------------------------------------------------------------------------
// Boundary zones

void Viewport::setBoundary(const us3d::Grid* grid)
{
    for (auto& [id, actor] : m_zones)
        m_renderer->RemoveActor(actor);
    m_zones.clear();
    if (!grid) {
        render();
        return;
    }
    const us3d::BoundaryFaces& b = grid->boundary;
    vtkNew<vtkPoints> points;
    points->SetNumberOfPoints(b.numNodes());
    for (int64_t n = 0; n < b.numNodes(); ++n)
        points->SetPoint(n, &b.xyz[3 * static_cast<size_t>(n)]);
    std::map<int, vtkSmartPointer<vtkCellArray>> polys;
    for (const us3d::Zone& z : grid->zones)
        polys[z.id] = vtkSmartPointer<vtkCellArray>::New();
    for (int64_t f = 0; f < b.numFaces(); ++f) {
        const int32_t* n = &b.nodes[4 * static_cast<size_t>(f)];
        const vtkIdType ids[4] = {n[0], n[1], n[2], n[3]};
        polys[b.zone[static_cast<size_t>(f)]]->InsertNextCell(n[3] < 0 ? 3 : 4, ids);
    }
    for (auto& [id, cells] : polys) {
        vtkNew<vtkPolyData> poly;
        poly->SetPoints(points);
        poly->SetPolys(cells);
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(poly);
        mapper->ScalarVisibilityOff();
        auto actor = vtkSmartPointer<vtkActor>::New();
        actor->SetMapper(mapper); // pickable: right-drag turns about the surface under the cursor
        m_renderer->AddActor(actor);
        m_zones[id] = actor;
    }
    resetCamera();
}

void Viewport::setZoneStyle(int zoneId, const ZoneStyle& style)
{
    const auto it = m_zones.find(zoneId);
    if (it == m_zones.end())
        return;
    vtkActor* a = it->second;
    a->SetVisibility(style.visible && style.opacity > 0.0);
    a->GetProperty()->SetOpacity(style.opacity);
    a->GetProperty()->SetColor(style.color.redF(), style.color.greenF(), style.color.blueF());
    render();
}

// ---------------------------------------------------------------------------------------------
// Boxes

void Viewport::setBoxes(const std::vector<BoxItem>& boxes, int selected)
{
    for (auto& [id, actor] : m_outlines)
        m_renderer->RemoveActor(actor);
    m_outlines.clear();
    m_boxColors.clear();
    m_boxes = boxes;
    m_selected = selected;
    if (std::none_of(boxes.begin(), boxes.end(), [&](const BoxItem& b) { return b.id == m_hovered; }))
        m_hovered = -1;
    for (const BoxItem& b : boxes) {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(outlineOf(b.geometry));
        auto actor = vtkSmartPointer<vtkActor>::New();
        actor->SetMapper(mapper);
        actor->GetProperty()->SetLineWidth(2.0f);
        actor->GetProperty()->LightingOff();
        actor->SetVisibility(b.visible && b.outline && m_showOutlines);
        actor->PickableOff();
        m_renderer->AddActor(actor);
        m_outlines[b.id] = actor;
        m_boxColors[b.id] = b.color;
        const auto p = m_previews.find(b.id);
        if (p != m_previews.end()) {
            for (auto& s : p->second.slices)
                if (s)
                    s->SetVisibility(b.visible);
            if (p->second.volume)
                p->second.volume->SetVisibility(b.visible);
        }
    }
    updateOutlineColors();
    render();
}

bool Viewport::outlineShown(int id) const
{
    const auto it = m_outlines.find(id);
    return it != m_outlines.end() && it->second->GetVisibility();
}

void Viewport::setOutlinesVisible(bool on)
{
    m_showOutlines = on;
    for (const BoxItem& b : m_boxes) {
        const auto it = m_outlines.find(b.id);
        if (it != m_outlines.end())
            it->second->SetVisibility(b.visible && b.outline && on);
    }
    render();
}

void Viewport::setBackground(GradientStyle style, const QColor& first, const QColor& second)
{
    // The plain colour shows only if the texture can't be drawn.
    m_renderer->SetBackground((first.redF() + second.redF()) / 2, (first.greenF() + second.greenF()) / 2,
                              (first.blueF() + second.blueF()) / 2);
    m_renderer->SetBackgroundTexture(gradientTexture(style, first, second));
    m_renderer->TexturedBackgroundOn();
    // Text that reads on it: dark on light backgrounds, light on dark ones.
    const auto luminance = [](const QColor& c) { return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF(); };
    const double l = (luminance(first) + luminance(second)) / 2;
    const double text = l < 0.5 ? 0.92 : 0.1;
    m_scalarBar->GetTitleTextProperty()->SetColor(text, text, text);
    m_scalarBar->GetLabelTextProperty()->SetColor(text, text, text);
    for (vtkCaptionActor2D* caption :
         {m_axes->GetXAxisCaptionActor2D(), m_axes->GetYAxisCaptionActor2D(), m_axes->GetZAxisCaptionActor2D()})
        caption->GetCaptionTextProperty()->SetColor(text, text, text);
    render();
}

void Viewport::setHighlightColors(const QColor& hovered, const QColor& selected)
{
    m_hoveredColor = hovered;
    m_selectedColor = selected;
    updateOutlineColors();
    render();
}

void Viewport::updateOutlineColors()
{
    for (auto& [id, actor] : m_outlines) {
        const QColor c = id == m_selected ? m_selectedColor : id == m_hovered ? m_hoveredColor : m_boxColors[id];
        actor->GetProperty()->SetColor(c.redF(), c.greenF(), c.blueF());
        actor->GetProperty()->SetLineWidth(id == m_selected || id == m_hovered ? 3.0f : 2.0f);
    }
}

void Viewport::setHoveredBox(int id)
{
    if (id == m_hovered)
        return;
    m_hovered = id;
    updateOutlineColors();
    render();
}

void Viewport::removePreview(int id)
{
    const auto it = m_previews.find(id);
    if (it == m_previews.end())
        return;
    for (auto& s : it->second.slices)
        if (s)
            m_renderer->RemoveActor(s);
    if (it->second.volume)
        m_renderer->RemoveVolume(it->second.volume);
    m_previews.erase(it);
    m_scalarBar->SetVisibility(!m_previews.empty());
    render();
}

void Viewport::setPreview(const BoxItem& box, const BoxPreview* preview, const TransferFunction& tf)
{
    removePreview(box.id);
    m_tf = tf;
    if (!preview || !preview->extraction || preview->values.empty())
        return;
    const ExtractionBox& g = preview->extraction->box;
    Preview p;
    p.stale = preview->stale;
    const Vec3 s = g.size();
    p.unitLength = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]) / 50.0;

    if (box.mode == DisplayMode::Slices) {
        for (int a = 0; a < 3; ++a) {
            const int64_t layer = std::clamp<int64_t>(static_cast<int64_t>(box.slices[a] * double(g.voxels[a])), 0, g.voxels[a] - 1);
            vtkNew<vtkPolyDataMapper> mapper;
            mapper->SetInputData(sliceOf(g, preview->values, a, layer));
            mapper->SetScalarModeToUseCellData();
            auto actor = vtkSmartPointer<vtkActor>::New();
            actor->SetMapper(mapper);
            actor->GetProperty()->LightingOff();
            actor->SetVisibility(box.visible); // pickable, as the zones
            styleSlice(actor, p.stale);
            m_renderer->AddActor(actor);
            p.slices[a] = actor;
        }
    } else {
        // Point values at voxel centres, so the ray caster interpolates between voxels. Voxels
        // without a value are cut away by a binary mask; their scalar (needed for interpolation
        // next to them) is the range's minimum.
        vtkNew<vtkImageData> image, mask;
        const Quaternion::Matrix3 r = g.axes();
        const Vec3 first = toWorld(g, r, g.origin(), g.voxelSize / 2, g.voxelSize / 2, g.voxelSize / 2);
        double direction[9];
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                direction[3 * row + col] = r[row][col];
        for (vtkImageData* im : {image.Get(), mask.Get()}) {
            im->SetDimensions(int(g.voxels[0]), int(g.voxels[1]), int(g.voxels[2]));
            im->SetOrigin(first.data());
            im->SetSpacing(g.voxelSize, g.voxelSize, g.voxelSize);
            im->SetDirectionMatrix(direction);
        }
        vtkNew<vtkFloatArray> values;
        values->SetName("value");
        values->SetNumberOfValues(static_cast<vtkIdType>(preview->values.size()));
        vtkNew<vtkUnsignedCharArray> keep;
        keep->SetNumberOfValues(values->GetNumberOfValues());
        const float fill = static_cast<float>(tf.min);
        for (size_t i = 0; i < preview->values.size(); ++i) {
            const float v = preview->values[i];
            values->SetValue(static_cast<vtkIdType>(i), std::isnan(v) ? fill : v);
            keep->SetValue(static_cast<vtkIdType>(i), std::isnan(v) ? 0 : 255);
        }
        image->GetPointData()->SetScalars(values);
        mask->GetPointData()->SetScalars(keep);

        vtkNew<vtkGPUVolumeRayCastMapper> mapper;
        mapper->SetInputData(image);
        mapper->SetMaskInput(mask);
        mapper->SetMaskTypeToBinary();
        p.volume = vtkSmartPointer<vtkVolume>::New();
        p.volume->SetMapper(mapper);
        p.volume->SetVisibility(box.visible);
        p.volume->PickableOff();
        styleVolume(p);
        m_renderer->AddVolume(p.volume);
    }
    m_previews[box.id] = p;
    m_scalarBar->SetLookupTable(colorsOf(tf));
    m_scalarBar->SetVisibility(true);
    render();
}

void Viewport::styleSlice(vtkActor* actor, bool stale)
{
    auto* mapper = vtkPolyDataMapper::SafeDownCast(actor->GetMapper());
    mapper->SetLookupTable(colorsOf(m_tf));
    mapper->UseLookupTableScalarRangeOn();
    // A stale preview stays on screen, faded, until the next Compute (ADR 0008).
    actor->GetProperty()->SetOpacity(stale ? 0.35 : 1.0);
}

void Viewport::styleVolume(Preview& p)
{
    vtkNew<vtkPiecewiseFunction> opacity;
    for (const QPointF& pt : m_tf.opacity)
        opacity->AddPoint(valueAt(m_tf, pt.x()), std::clamp(pt.y(), 0.0, 1.0));
    vtkNew<vtkVolumeProperty> property;
    property->SetColor(colorsOf(m_tf));
    property->SetScalarOpacity(opacity);
    property->SetScalarOpacityUnitDistance(p.unitLength / std::max(1e-3, m_tf.opacityScale) * (p.stale ? 4.0 : 1.0));
    property->SetInterpolationTypeToLinear();
    property->ShadeOff();
    p.volume->SetProperty(property);
}

void Viewport::setTransferFunction(const TransferFunction& tf, const QString& variable)
{
    m_tf = tf;
    for (auto& [id, p] : m_previews) {
        for (auto& s : p.slices)
            if (s)
                styleSlice(s, p.stale);
        if (p.volume)
            styleVolume(p);
    }
    m_scalarBar->SetLookupTable(colorsOf(tf));
    m_scalarBar->SetTitle(variable.toUtf8().constData());

    m_scalarBar->SetVisibility(!m_previews.empty());
    render();
}

// ---------------------------------------------------------------------------------------------
// Gizmo

void Viewport::showGizmo(const ExtractionBox& box)
{
    TransformGizmo::Frame frame;
    frame.center = box.center;
    const Vec3 s = box.size();
    frame.half = {s[0] / 2, s[1] / 2, s[2] / 2};
    const Quaternion::Matrix3 r = box.axes();
    for (int c = 0; c < 3; ++c)
        frame.axes[c] = {r[0][c], r[1][c], r[2][c]};
    m_gizmo->setDevicePixelRatio(m_widget->devicePixelRatioF());
    if (m_gizmo->isVisible())
        m_gizmo->setFrame(frame);
    else
        m_gizmo->show(frame, true);
    render();
}

void Viewport::hideGizmo()
{
    if (!m_gizmo->isVisible())
        return;
    if (m_gizmoDragging) {
        m_gizmoDragging = false;
        emit gizmoDragFinished(true);
    }
    m_gizmo->hide();
    render();
}

bool Viewport::cancelDrag()
{
    if (!m_gizmoDragging)
        return false;
    m_gizmoDragging = false;
    m_gizmo->setHighlight(TransformGizmo::Part::None);
    emit gizmoDragFinished(true);
    render();
    return true;
}

// ---------------------------------------------------------------------------------------------
// Camera

void Viewport::fitAll()
{
    m_renderer->ResetCamera();
    m_renderer->ResetCameraScreenSpace(0.9);
    render();
}

void Viewport::resetCamera()
{
    vtkCamera* camera = m_renderer->GetActiveCamera();
    camera->SetFocalPoint(0.0, 0.0, 0.0);
    camera->SetPosition(1.0, -1.0, 1.0);
    camera->SetViewUp(0.0, 0.0, 1.0);
    fitAll();
}

// Copied from solver_set_bcs (src/gui/viewport_manager.cpp), 2026-12-13.
void Viewport::setPerspective(bool on)
{
    vtkCamera* camera = m_renderer->GetActiveCamera();
    if (on == !camera->GetParallelProjection())
        return;
    // Half the view height at the focal point: tan(angle/2) * distance == parallel scale.
    const double halfAngle = std::tan(camera->GetViewAngle() * std::numbers::pi / 360.0);
    if (on) {
        // Dolly so the focal plane shows what the orthographic view did.
        double fp[3], pos[3];
        camera->GetFocalPoint(fp);
        camera->GetPosition(pos);
        const double scale = camera->GetParallelScale() / halfAngle / camera->GetDistance();
        for (int i = 0; i < 3; ++i)
            pos[i] = fp[i] + (pos[i] - fp[i]) * scale;
        camera->SetPosition(pos);
    } else {
        camera->SetParallelScale(camera->GetDistance() * halfAngle);
    }
    camera->SetParallelProjection(!on);
    m_renderer->ResetCameraClippingRange();
    render();
}

// Copied from solver_set_bcs (src/gui/viewport_manager.cpp), 2026-12-13.
void Viewport::alignToClosestAxis()
{
    // Index (0..2) and sign of the world axis most aligned with v.
    const auto dominantAxis = [](const std::array<double, 3>& v, int exclude) {
        int best = -1;
        for (int i = 0; i < 3; ++i) {
            if (i == exclude)
                continue;
            if (best < 0 || std::abs(v[static_cast<size_t>(i)]) > std::abs(v[static_cast<size_t>(best)]))
                best = i;
        }
        return std::pair{best, v[static_cast<size_t>(best)] >= 0.0 ? 1.0 : -1.0};
    };
    vtkCamera* camera = m_renderer->GetActiveCamera();
    std::array<double, 3> pos{}, fp{}, up{};
    camera->GetPosition(pos.data());
    camera->GetFocalPoint(fp.data());
    camera->GetViewUp(up.data());
    const std::array<double, 3> dir{pos[0] - fp[0], pos[1] - fp[1], pos[2] - fp[2]};
    const double dist = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    if (dist == 0.0)
        return;
    const auto [viewAxis, viewSign] = dominantAxis(dir, -1);
    const auto [upAxis, upSign] = dominantAxis(up, viewAxis);
    std::array<double, 3> newPos = fp;
    newPos[static_cast<size_t>(viewAxis)] += viewSign * dist;
    std::array<double, 3> newUp{0.0, 0.0, 0.0};
    newUp[static_cast<size_t>(upAxis)] = upSign;
    camera->SetPosition(newPos.data());
    camera->SetViewUp(newUp.data());
    m_renderer->ResetCameraClippingRange();
    render();
}

CameraState Viewport::camera() const
{
    vtkCamera* c = m_renderer->GetActiveCamera();
    CameraState s;
    c->GetPosition(s.position.data());
    c->GetFocalPoint(s.focalPoint.data());
    c->GetViewUp(s.viewUp.data());
    s.parallel = c->GetParallelProjection();
    s.parallelScale = c->GetParallelScale();
    s.viewAngle = c->GetViewAngle();
    return s;
}

void Viewport::setCamera(const CameraState& s)
{
    vtkCamera* c = m_renderer->GetActiveCamera();
    c->SetPosition(s.position.data());
    c->SetFocalPoint(s.focalPoint.data());
    c->SetViewUp(s.viewUp.data());
    c->SetParallelProjection(s.parallel);
    c->SetParallelScale(s.parallelScale);
    c->SetViewAngle(s.viewAngle);
    m_renderer->ResetCameraClippingRange();
    render();
}

void Viewport::viewAlong(int axis, int sign)
{
    vtkCamera* camera = m_renderer->GetActiveCamera();
    double position[3] = {0.0, 0.0, 0.0};
    position[axis] = -sign; // the camera sits behind, looking along +sign
    camera->SetFocalPoint(0.0, 0.0, 0.0);
    camera->SetPosition(position);
    camera->SetViewUp(axis == 2 ? 0.0 : 0.0, axis == 2 ? 1.0 : 0.0, axis == 2 ? 0.0 : 1.0);
    fitAll();
}

void Viewport::render()
{
    m_renderWindow->Render();
}

// ---------------------------------------------------------------------------------------------
// Mouse

std::array<double, 2> Viewport::toDisplay(const QPoint& pos) const
{
    const double dpr = m_widget->devicePixelRatioF();
    const int* size = m_renderWindow->GetSize();
    return {pos.x() * dpr, size[1] - 1 - pos.y() * dpr};
}

bool Viewport::surfaceAt(const QPoint& pos, double world[3]) const
{
    const auto [x, y] = toDisplay(pos);
    return IcbmInteractorStyle::pickSurface(m_renderer, static_cast<int>(x), static_cast<int>(y), world);
}

int Viewport::boxAt(const QPoint& pos) const
{
    // The mouse ray, from the near to the far clipping plane.
    const auto [x, y] = toDisplay(pos);
    double ends[2][4];
    for (int k = 0; k < 2; ++k) {
        m_renderer->SetDisplayPoint(x, y, k);
        m_renderer->DisplayToWorld();
        m_renderer->GetWorldPoint(ends[k]);
        for (int a = 0; a < 3; ++a)
            ends[k][a] /= ends[k][3];
    }
    int best = -1;
    double bestT = std::numeric_limits<double>::max();
    for (const BoxItem& b : m_boxes) {
        if (!b.visible)
            continue;
        // Slab test in the box's frame.
        const Quaternion::Matrix3 r = b.geometry.axes();
        const Vec3 o = b.geometry.origin(), s = b.geometry.size();
        double lo = 0.0, hi = 1.0;
        for (int a = 0; a < 3 && lo <= hi; ++a) {
            double p = 0.0, d = 0.0;
            for (int row = 0; row < 3; ++row) {
                p += r[row][a] * (ends[0][row] - o[row]);
                d += r[row][a] * (ends[1][row] - ends[0][row]);
            }
            if (std::abs(d) < 1e-300) {
                if (p < 0.0 || p > s[a])
                    lo = 2.0;
                continue;
            }
            double t0 = -p / d, t1 = (s[a] - p) / d;
            if (t0 > t1)
                std::swap(t0, t1);
            lo = std::max(lo, t0);
            hi = std::min(hi, t1);
        }
        if (lo <= hi && lo < bestT) {
            bestT = lo;
            best = b.id;
        }
    }
    return best;
}

bool Viewport::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != m_widget)
        return QObject::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::HoverMove:
        // VTK treats HoverMove like MouseMove, but hover positions are whole pixels trailing
        // the cursor. Mouse tracking is on, so MouseMove covers hover.
        return true;
    case QEvent::MouseButtonDblClick: {
        auto* me = static_cast<QMouseEvent*>(event);
        if (me->button() != Qt::LeftButton)
            break;
        emit boxPicked(boxAt(me->position().toPoint()));
        return true;
    }
    case QEvent::MouseButtonPress: {
        auto* me = static_cast<QMouseEvent*>(event);
        if (me->button() != Qt::LeftButton)
            break;
        if (m_gizmo->isVisible()) {
            const auto [x, y] = toDisplay(me->position().toPoint());
            const TransformGizmo::Part part = m_gizmo->partAt(x, y);
            if (part != TransformGizmo::Part::None) {
                m_gizmo->beginDrag(part, x, y);
                m_gizmoDragging = m_gizmo->dragPart() != TransformGizmo::Part::None;
                if (m_gizmoDragging)
                    emit gizmoDragStarted();
                render();
            }
        }
        return true; // the left button is ours; VTK never sees it
    }
    case QEvent::MouseMove: {
        auto* me = static_cast<QMouseEvent*>(event);
        const QPoint pos = me->position().toPoint();
        if (m_gizmoDragging) {
            const auto [x, y] = toDisplay(pos);
            emit gizmoDragged(m_gizmo->dragPart(), m_gizmo->dragAmount(x, y, me->modifiers() & Qt::ShiftModifier),
                              me->modifiers() & Qt::ShiftModifier);
            return true;
        }
        if (me->buttons() == Qt::NoButton) {
            TransformGizmo::Part part = TransformGizmo::Part::None;
            if (m_gizmo->isVisible()) {
                const auto [x, y] = toDisplay(pos);
                part = m_gizmo->partAt(x, y);
                m_gizmo->setHighlight(part);
            }
            setHoveredBox(part == TransformGizmo::Part::None ? boxAt(pos) : -1);
            render();
        }
        break; // VTK still sees moves (camera drags need them)
    }
    case QEvent::MouseButtonRelease: {
        auto* me = static_cast<QMouseEvent*>(event);
        if (me->button() != Qt::LeftButton)
            break;
        if (m_gizmoDragging) {
            m_gizmoDragging = false;
            m_gizmo->setHighlight(TransformGizmo::Part::None);
            emit gizmoDragFinished(false);
            render();
        }
        return true;
    }
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}
