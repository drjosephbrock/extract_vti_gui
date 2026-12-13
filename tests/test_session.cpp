// Session files (.evti): a full round trip, paths after the folder moves, defaults for missing
// keys, and files that aren't sessions.
#undef NDEBUG // the asserts are the test, keep them in Release builds
#include "app/session.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cassert>
#include <cmath>
#include <cstdio>

namespace {

bool near(double a, double b)
{
    return std::abs(a - b) < 1e-12;
}

void write(const QString& file, const QByteArray& text)
{
    QFile f(file);
    assert(f.open(QIODevice::WriteOnly));
    f.write(text);
}

Session sample(const QDir& dir)
{
    Session s;
    s.gridPath = dir.filePath("case/grid.h5");
    s.dataPath = dir.filePath("case/data.h5");
    s.run = "run_3";
    s.coloredVariable = "T";
    BoxItem a;
    a.name = "Wake";
    a.geometry = ExtractionBox::around({1.5, -2.0, 0.25}, {2.0, 1.0, 0.5}, 0.125,
                                       Quaternion::fromAxisAngle({1.0, 1.0, 0.0}, 20.0));
    a.color = QColor(10, 200, 30);
    a.visible = false;
    a.outline = false;
    a.mode = DisplayMode::Volume;
    a.slices = {0.1, 0.5, 0.9};
    BoxItem b;
    b.name = "Nose \"tip\""; // quotes survive JSON
    b.geometry = ExtractionBox::around({0, 0, 0}, {1, 1, 1}, 0.25);
    b.color = QColor(255, 128, 0);
    s.boxes = {a, b};
    s.selectedBox = 1;
    TransferFunction tf;
    tf.preset = "Viridis";
    tf.autoRange = false;
    tf.min = 200.0;
    tf.max = 450.5;
    tf.log = true;
    tf.opacity = {{0.0, 0.1}, {0.4, 0.8}, {1.0, 0.2}};
    tf.opacityScale = 3.5;
    s.transferFunctions["T"] = tf;
    s.exportFolder = dir.filePath("out");
    s.exportPattern = "{box}_{run}.vti";
    s.exportVariables = {"rho", "T"};
    s.exportFloat64 = true;
    s.exportVelocity = false;
    s.zones[6] = ZoneStyle{true, 0.5, QColor(1, 2, 3)};
    s.zones[4] = ZoneStyle{false, 1.0, QColor(200, 200, 205)};
    CameraState c;
    c.position = {10, -10, 10};
    c.focalPoint = {1, 2, 3};
    c.viewUp = {0, 0, 1};
    c.parallel = false;
    c.parallelScale = 4.25;
    c.viewAngle = 25.0;
    s.camera = c;
    return s;
}

void testRoundTrip(const QDir& dir)
{
    const Session s = sample(dir);
    const QString file = dir.filePath("a.evti");
    assert(saveSession(s, file).isEmpty());
    QString error;
    const std::optional<Session> r = loadSession(file, &error);
    assert(r && error.isEmpty());
    assert(r->gridPath == s.gridPath && r->dataPath == s.dataPath); // missing files keep their path
    assert(r->run == "run_3" && r->coloredVariable == "T");
    assert(r->boxes.size() == 2 && r->selectedBox == 1);
    for (size_t i = 0; i < 2; ++i) {
        const BoxItem &x = s.boxes[i], &y = r->boxes[i];
        assert(x.name == y.name && x.color == y.color && x.visible == y.visible && x.outline == y.outline && x.mode == y.mode && x.slices == y.slices);
        assert(sameGeometry(x.geometry, y.geometry)); // bit for bit, rotation included
        assert(x.geometry.voxels == y.geometry.voxels && near(x.geometry.voxelSize, y.geometry.voxelSize));
    }
    const TransferFunction& tf = r->transferFunctions.at("T");
    assert(tf.preset == "Viridis" && !tf.autoRange && near(tf.min, 200.0) && near(tf.max, 450.5) && tf.log);
    assert(tf.opacity.size() == 3 && near(tf.opacity[1].x(), 0.4) && near(tf.opacity[1].y(), 0.8) && near(tf.opacityScale, 3.5));
    assert(r->exportFolder == s.exportFolder && r->exportPattern == s.exportPattern && r->exportVariables == s.exportVariables);
    assert(r->exportFloat64 && !r->exportVelocity);
    assert(r->zones.size() == 2 && near(r->zones.at(6).opacity, 0.5) && r->zones.at(6).color == QColor(1, 2, 3) &&
           !r->zones.at(4).visible);
    assert(r->camera && r->camera->position == s.camera->position && r->camera->focalPoint == s.camera->focalPoint);
    assert(!r->camera->parallel && near(r->camera->parallelScale, 4.25) && near(r->camera->viewAngle, 25.0));
    std::printf("round trip: ok\n");
}

void testMovedFolder(const QDir& dir)
{
    // A session beside its case, then the whole folder moved: the relative paths find the files.
    QDir().mkpath(dir.filePath("old/case"));
    write(dir.filePath("old/case/grid.h5"), "x");
    write(dir.filePath("old/case/data.h5"), "x");
    Session s = sample(QDir(dir.filePath("old")));
    assert(saveSession(s, dir.filePath("old/s.evti")).isEmpty());
    assert(QDir().rename(dir.filePath("old"), dir.filePath("new")));
    const std::optional<Session> r = loadSession(dir.filePath("new/s.evti"));
    assert(r);
    assert(r->gridPath == QDir::cleanPath(dir.filePath("new/case/grid.h5")));
    assert(r->dataPath == QDir::cleanPath(dir.filePath("new/case/data.h5")));
    std::printf("moved folder: ok\n");
}

void testDefaultsAndErrors(const QDir& dir)
{
    // The fewest keys: a grid and one box with only a name.
    const QString minimal = dir.filePath("min.evti");
    write(minimal, R"({"format": "extract_vti session", "version": 1, "grid": {"absolute": "/g.h5"},
                      "boxes": [{"name": "B", "voxels": [0, -3, 2.6], "orientation": [2, 0, 0, 0],
                                 "slices": [-1, 2, 0.5]}], "selectedBox": 7})");
    const std::optional<Session> r = loadSession(minimal);
    assert(r && r->gridPath == "/g.h5" && r->dataPath.isEmpty() && !r->camera);
    assert(r->boxes.size() == 1 && r->selectedBox == -1);
    const BoxItem& b = r->boxes[0];
    assert((b.geometry.voxels == std::array<int64_t, 3>{1, 1, 3})); // at least 1, rounded
    assert(near(b.geometry.orientation.w, 1.0));                       // normalised
    assert((b.slices == std::array<double, 3>{0.0, 1.0, 0.5}));       // clamped
    assert(b.mode == DisplayMode::Slices && b.visible && b.outline && r->exportVelocity);

    QString error;
    write(dir.filePath("bad.evti"), "{ not json");
    assert(!loadSession(dir.filePath("bad.evti"), &error) && error.contains("JSON"));
    write(dir.filePath("other.evti"), R"({"format": "something else"})");
    assert(!loadSession(dir.filePath("other.evti"), &error) && error.contains("not an Extract VTI session"));
    write(dir.filePath("newer.evti"), R"({"format": "extract_vti session", "version": 99, "grid": {"absolute": "/g"}})");
    assert(!loadSession(dir.filePath("newer.evti"), &error) && error.contains("newer"));
    write(dir.filePath("nogrid.evti"), R"({"format": "extract_vti session", "version": 1})");
    assert(!loadSession(dir.filePath("nogrid.evti"), &error) && error.contains("grid"));
    assert(!loadSession(dir.filePath("missing.evti"), &error));
    assert(!saveSession(sample(dir), dir.filePath("no/such/dir/x.evti")).isEmpty());
    std::printf("defaults and errors: ok\n");
}

} // namespace

int main()
{
    QTemporaryDir tmp;
    assert(tmp.isValid());
    const QDir dir(tmp.path());
    testRoundTrip(dir);
    testMovedFolder(dir);
    testDefaultsAndErrors(dir);
    return 0;
}
