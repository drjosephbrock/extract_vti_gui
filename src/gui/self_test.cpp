#include "gui/self_test.h"

#include "gui/main_window.h"
#include "gui/preferences.h"
#include "gui/viewport.h"
#include "gui/zone_panel.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QItemSelectionModel>
#include <QPushButton>
#include <QTableWidget>
#include <QVTKOpenGLNativeWidget.h>

#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;

void check(bool ok, const QString& what)
{
    std::printf("%s %s\n", ok ? "  ok  " : "FAILED", qPrintable(what));
    if (!ok)
        ++g_failures;
}

void settle()
{
    for (int i = 0; i < 5; ++i)
        QApplication::processEvents();
}

// Saves the viewport and returns how many pixels differ from the background's corner colour.
int64_t shoot(MainWindow& w, const QString& file)
{
    settle();
    w.viewport()->render();
    const QImage image = w.viewport()->widget()->grabFramebuffer();
    image.save(file);
    int64_t coloured = 0;
    for (int y = 0; y < image.height(); y += 2)
        for (int x = 0; x < image.width(); x += 2) {
            const QColor c = image.pixelColor(x, y);
            // Previews are coloured; the background and zones are grey.
            if (std::abs(c.red() - c.green()) > 40 || std::abs(c.blue() - c.green()) > 40)
                ++coloured;
        }
    return coloured;
}

QAction* findAction(MainWindow& w, const QString& text)
{
    for (QAction* a : w.findChildren<QAction*>())
        if (a->text() == text)
            return a;
    return nullptr;
}

} // namespace

int runSelfTest(MainWindow& w, const QStringList& args)
{
    if (args.size() < 5) {
        std::fprintf(stderr, "usage: extract_vti_gui --selftest grid.h5 data.h5 out_dir\n");
        return 2;
    }
    const QDir out(args[4]);
    QDir().mkpath(out.path());
    Project& p = w.project();
    QElapsedTimer timer;
    timer.start();

    check(w.openGrid(args[2]) && w.waitForJob() && p.grid(), "open grid");
    if (!p.grid())
        return 1;
    check(w.openDatafile(args[3]) && w.waitForJob() && p.datafile(), "open datafile");
    if (!p.datafile())
        return 1;
    std::printf("        %lld cells, run %s, colouring by %s (%.2f s)\n", static_cast<long long>(p.grid()->numCells),
                qPrintable(p.run()), qPrintable(p.variableName(p.coloredVariable())), timer.elapsed() / 1000.0);
    shoot(w, out.filePath("1_grid.png"));

    // A box around the sphere, then rotated 20° about z: two undo steps.
    const int id = w.createBox({0.0, 0.0, 0.0}, {3.0, 3.0, 3.0});
    BoxItem b = *p.box(id);
    b.geometry.orientation = Quaternion::fromAxisAngle({0.0, 0.0, 1.0}, 20.0);
    p.editBox(b, QStringLiteral("Rotate box"));
    check(p.undoStack()->count() == 2, "new box + rotate = 2 undo steps");
    check(p.isStale(id), "a new box is stale");
    const ExtractionBox::Vec3 s = p.box(id)->geometry.size();
    std::printf("        box %lld x %lld x %lld voxels, h = %g, size %.3f x %.3f x %.3f\n",
                static_cast<long long>(b.geometry.voxels[0]), static_cast<long long>(b.geometry.voxels[1]),
                static_cast<long long>(b.geometry.voxels[2]), b.geometry.voxelSize, s[0], s[1], s[2]);

    timer.restart();
    w.compute(false);
    check(w.waitForJob(), "compute");
    check(!p.isStale(id), "computed box is current");
    std::printf("        compute %.2f s\n", timer.elapsed() / 1000.0);
    const TransferFunction tf = p.transferFunction(p.coloredVariable());
    std::printf("        auto range %g .. %g\n", tf.min, tf.max);
    check(tf.max > tf.min, "automatic range from the preview");
    w.viewport()->fitAll();
    check(shoot(w, out.filePath("2_slices.png")) > 1000, "slices drawn in colour");

    w.grab().save(out.filePath("2_window.png"));

    b = *p.box(id);
    b.mode = DisplayMode::Volume;
    p.editBox(b, QStringLiteral("Display mode"));
    check(!p.isStale(id), "changing the display mode keeps the preview");
    check(shoot(w, out.filePath("3_volume.png")) > 1000, "volume drawn in colour");

    // Denser volume through the transfer function.
    TransferFunction dense = tf;
    dense.opacityScale = 10.0;
    p.setTransferFunction(p.coloredVariable(), dense);
    shoot(w, out.filePath("4_volume_dense.png"));

    p.undoStack()->undo();
    check(p.box(id)->mode == DisplayMode::Slices, "undo restores slices");
    p.undoStack()->redo();

    // Moving the box makes it stale, the preview stays (faded).
    b = *p.box(id);
    b.geometry.center[0] += 0.5;
    p.editBox(b, QStringLiteral("Move box"));
    check(p.isStale(id) && p.preview(id) && p.preview(id)->extraction, "moved box: stale, preview kept");
    shoot(w, out.filePath("5_moved_stale.png"));
    p.undoStack()->undo();

    Project::ExportSettings settings;
    settings.folder = out.path();
    timer.restart();
    check(w.exportBoxes({id}, settings) && w.waitForJob(), "export");
    const QString file = out.filePath(QStringLiteral("Box 1_data_%1.vti").arg(p.run()));
    // Every variable plus velocity as Float32, and the Int8 mask, after the XML header.
    const int64_t payload = int64_t(p.box(id)->geometry.numVoxels()) * (4 * int64_t(p.datafile()->variables().size() + 3) + 1);
    check(QFileInfo(file).size() > payload, QStringLiteral("wrote %1 (%2 bytes, %3 s)")
                                             .arg(QFileInfo(file).fileName())
                                             .arg(QFileInfo(file).size())
                                             .arg(timer.elapsed() / 1000.0));

    // ---- View: shortcuts, align, outlines, background ----
    QAction* fit = findAction(w, "Fit All");
    QAction* align = findAction(w, "Align to Closest Axis");
    QAction* outlines = findAction(w, "Box Outlines");
    check(fit && fit->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_F), "Fit All on Cmd+F (Ctrl+F on Linux)");
    check(align && align->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_A), "Align on Cmd+A (Ctrl+A on Linux)");
    if (align) {
        align->trigger(); // from the isometric view
        const CameraState c = w.viewport()->camera();
        int nonzero = 0;
        for (int a = 0; a < 3; ++a)
            nonzero += std::abs(c.position[a] - c.focalPoint[a]) > 1e-9;
        const int upAxes = (std::abs(c.viewUp[0]) > 1e-9) + (std::abs(c.viewUp[1]) > 1e-9) + (std::abs(c.viewUp[2]) > 1e-9);
        check(nonzero == 1 && upAxes == 1, "aligned: view along one axis, up along another");
        shoot(w, out.filePath("6_aligned.png"));
    }
    {
        // Right-drag pivot: a surface under the middle, nothing over empty space (the picker used to
        // take the themed background for a prop there).
        const QWidget* vw = w.viewport()->widget();
        double world[3];
        check(w.viewport()->surfaceAt(vw->rect().center(), world), "pivot: surface under the middle");
        check(!w.viewport()->surfaceAt(QPoint(vw->width() - 3, 3), world), "pivot: none over empty space");
    }
    if (auto* zones = w.findChild<ZonePanel*>(); zones && zones->styles().size() >= 3) {
        // Show Selected Only: select two rows, the rest go; Show All brings everything back.
        const std::map<int, Viewport::ZoneStyle> before = zones->styles();
        auto* table = zones->findChild<QTableWidget*>(QStringLiteral("zones"));
        QPushButton* only = nullptr;
        for (QPushButton* b : zones->findChildren<QPushButton*>())
            if (b->text() == QStringLiteral("Show Selected Only"))
                only = b;
        table->clearSelection();
        check(only && !only->isEnabled(), "Show Selected Only needs a selection");
        table->selectionModel()->select(table->model()->index(0, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        table->selectionModel()->select(table->model()->index(1, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        const std::vector<int> picked = zones->selectedZones();
        check(only && only->isEnabled() && picked.size() == 2, "two zones selected");
        if (only)
            only->click();
        std::vector<int> shown;
        for (const auto& [id, st] : zones->styles())
            if (st.visible)
                shown.push_back(id);
        std::vector<int> want = picked;
        std::sort(want.begin(), want.end());
        check(shown == want && table->item(2, 0)->checkState() == Qt::Unchecked && zones->selectedZones() == picked,
              "Show Selected Only: just those two shown, the rest unticked, the selection kept");
        shoot(w, out.filePath("7_selected_zones_only.png"));
        zones->showAll();
        check(std::all_of(zones->styles().begin(), zones->styles().end(), [](const auto& z) { return z.second.visible; }),
              "Show All shows every zone");
        for (const auto& [id, st] : before)
            zones->setStyle(id, st);
        table->clearSelection();
    }
    check(p.box(p.selectedBox()) && w.viewport()->gizmoVisible(), "gizmo on the selected box");
    if (outlines) {
        outlines->trigger();
        check(!w.viewport()->outlinesVisible(), "Box Outlines toggles off");
        check(!w.viewport()->gizmoVisible(), "gizmo hidden with the outlines");
        shoot(w, out.filePath("7_no_outlines.png"));
        outlines->trigger();
        check(w.viewport()->outlinesVisible(), "Box Outlines toggles back on");
        check(w.viewport()->gizmoVisible(), "gizmo back with the outlines");
    }
    if (const BoxItem* sel = p.box(p.selectedBox())) {
        BoxItem hidden = *sel;
        hidden.visible = false;
        p.editBox(hidden, QStringLiteral("Hide box"));
        check(!w.viewport()->gizmoVisible(), "gizmo hidden with its box");
        p.undoStack()->undo();
        check(p.box(p.selectedBox())->visible && w.viewport()->gizmoVisible(), "gizmo back when the box is shown (undo)");
    }
    if (const BoxItem* sel = p.box(p.selectedBox())) {
        // The box's own Outline switch: outline and gizmo go, the preview stays.
        const int64_t shown = shoot(w, out.filePath("7_outline_on.png"));
        BoxItem bare = *sel;
        bare.outline = false;
        p.editBox(bare, QStringLiteral("Hide outline"));
        const int64_t without = shoot(w, out.filePath("7_outline_off.png"));
        check(!w.viewport()->outlineShown(bare.id) && !w.viewport()->gizmoVisible(),
              "box Outline off hides its outline and gizmo");
        check(without > shown / 2 && without < shown,
              QStringLiteral("its preview stays (%1 coloured pixels, %2 with outline and gizmo)").arg(without).arg(shown));
        p.undoStack()->undo();
        check(w.viewport()->outlineShown(bare.id) && w.viewport()->gizmoVisible(), "outline and gizmo back (undo)");
    }
    {
        // L3Dv2's preferences: the Dark theme through the dialog's Apply (shown, not saved: the
        // dialog leaves saving to its owner), then back to what was in effect.
        const Preferences before = w.preferences();
        PreferencesDialog dialog(before, &w);
        QObject::connect(&dialog, &PreferencesDialog::applied, &w, [&](const Preferences& pr) { w.applyPreferences(pr); });
        dialog.show();
        settle();
        dialog.grab().save(out.filePath("preferences.png"));
        dialog.chooseTheme(QStringLiteral("Dark"));
        dialog.apply();
        check(w.preferences().theme == QStringLiteral("Dark") && w.preferences().background1 == QColor(25, 25, 30),
              "Dark theme applied (L3Dv2's colours)");
        w.viewport()->resetCamera();
        const QImage dark = (shoot(w, out.filePath("8_dark_background.png")), w.viewport()->widget()->grabFramebuffer());
        check(dark.pixelColor(2, 2).lightness() < 60 && dark.pixelColor(2, dark.height() - 3).lightness() > dark.pixelColor(2, 2).lightness(),
              "dark gradient background (dark top, lighter bottom)");
        Preferences diagonal = w.preferences();
        diagonal.gradient = GradientStyle::Horizontal;
        w.applyPreferences(diagonal);
        const QImage across = w.viewport()->widget()->grabFramebuffer();
        const int mid = across.height() / 2;
        check(across.pixelColor(2, mid).lightness() + 20 < across.pixelColor(across.width() - 3, mid).lightness(),
              "left-to-right gradient (dark left, lighter right)");
        dialog.reject();
        w.applyPreferences(before);
        check(w.preferences() == before, "preferences put back");
    }
    w.grab().save(out.filePath("window.png"));

    // ---- Session: save, change everything, open it again ----
    const QString session = out.filePath("selftest.evti");
    const Session before = w.currentSession();
    check(w.saveSession(session) && !w.isWindowModified(), "save session");
    p.deleteBox(id);
    p.setColoredVariable(0);
    w.viewport()->viewAlong(0, 1);
    check(w.isWindowModified(), "changes mark the window modified");
    check(w.openSession(session) && w.waitForJob(), "open session");
    const Session after = w.currentSession();
    check(p.boxes().size() == 1 && p.boxes()[0].name == before.boxes[0].name &&
              sameGeometry(p.boxes()[0].geometry, before.boxes[0].geometry) && p.boxes()[0].mode == before.boxes[0].mode,
          "session boxes restored");
    check(p.isStale(p.boxes()[0].id) && p.selectedBox() == p.boxes()[0].id, "restored box is stale and selected");
    check(after.coloredVariable == before.coloredVariable && after.run == before.run, "run and coloured variable restored");
    check(after.camera && before.camera && after.camera->position == before.camera->position, "camera restored");
    check(std::abs(after.transferFunctions.at("T").opacityScale - 10.0) < 1e-12, "transfer function restored");
    check(!w.isWindowModified() && w.sessionPath() == QFileInfo(session).absoluteFilePath(), "opened session is unmodified");
    w.compute(false);
    check(w.waitForJob() && !p.isStale(p.boxes()[0].id), "compute after opening a session");
    shoot(w, out.filePath("9_session_reopened.png"));

    std::printf("%s: %d failure(s); screenshots in %s\n", g_failures ? "FAILED" : "PASSED", g_failures, qPrintable(out.path()));
    return g_failures ? 1 : 0;
}
