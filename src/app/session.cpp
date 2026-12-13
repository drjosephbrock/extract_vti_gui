#include "app/session.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

constexpr const char* kFormat = "extract_vti session";
constexpr int kVersion = 1;

template <size_t N>
QJsonArray toArray(const std::array<double, N>& v)
{
    QJsonArray a;
    for (const double x : v)
        a.append(x);
    return a;
}

template <typename T, size_t N>
std::array<T, N> fromArray(const QJsonValue& value, std::array<T, N> fallback)
{
    const QJsonArray a = value.toArray();
    if (a.size() != static_cast<qsizetype>(N))
        return fallback;
    for (size_t i = 0; i < N; ++i)
        fallback[i] = static_cast<T>(a[static_cast<qsizetype>(i)].toDouble());
    return fallback;
}

QJsonObject pathObject(const QString& path, const QDir& base)
{
    if (path.isEmpty())
        return {};
    const QString absolute = QFileInfo(path).absoluteFilePath();
    return {{"path", base.relativeFilePath(absolute)}, {"absolute", absolute}};
}

QString resolvePath(const QJsonValue& value, const QDir& base)
{
    const QJsonObject o = value.toObject();
    const QString relative = o.value("path").toString();
    const QString absolute = o.value("absolute").toString();
    if (!relative.isEmpty() && QFileInfo::exists(base.filePath(relative)))
        return QDir::cleanPath(base.absoluteFilePath(relative));
    if (!absolute.isEmpty())
        return absolute;
    return relative.isEmpty() ? QString() : QDir::cleanPath(base.absoluteFilePath(relative));
}

QJsonObject boxToJson(const BoxItem& b)
{
    const ExtractionBox& g = b.geometry;
    const Quaternion& q = g.orientation;
    return {
        {"name", b.name},
        {"center", toArray(g.center)},
        {"orientation", QJsonArray{q.w, q.x, q.y, q.z}},
        {"voxels", QJsonArray{double(g.voxels[0]), double(g.voxels[1]), double(g.voxels[2])}},
        {"voxelSize", g.voxelSize},
        {"color", b.color.name()},
        {"visible", b.visible},
        {"outline", b.outline},
        {"display", b.mode == DisplayMode::Volume ? "volume" : "slices"},
        {"slices", toArray(b.slices)},
    };
}

BoxItem boxFromJson(const QJsonObject& o)
{
    BoxItem b;
    b.name = o.value("name").toString();
    ExtractionBox& g = b.geometry;
    g.center = fromArray(o.value("center"), g.center);
    const auto q = fromArray(o.value("orientation"), std::array<double, 4>{1.0, 0.0, 0.0, 0.0});
    g.orientation = Quaternion{q[0], q[1], q[2], q[3]};
    // Normalise only a hand-edited value: doing it always moves the last bit of a saved one, and
    // the box would no longer be the same geometry it was (ADR 0008).
    const double norm2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (std::abs(norm2 - 1.0) > 1e-12)
        g.orientation = g.orientation.normalized();
    const auto n = fromArray(o.value("voxels"), std::array<double, 3>{1.0, 1.0, 1.0});
    for (int a = 0; a < 3; ++a)
        g.voxels[static_cast<size_t>(a)] = std::max<int64_t>(1, static_cast<int64_t>(std::llround(n[static_cast<size_t>(a)])));
    g.voxelSize = o.value("voxelSize").toDouble(1.0);
    if (!(g.voxelSize > 0.0))
        g.voxelSize = 1.0;
    b.color = QColor(o.value("color").toString("#e07020"));
    b.visible = o.value("visible").toBool(true);
    b.outline = o.value("outline").toBool(true); // absent in older sessions
    b.mode = o.value("display").toString() == "volume" ? DisplayMode::Volume : DisplayMode::Slices;
    b.slices = fromArray(o.value("slices"), b.slices);
    for (double& s : b.slices)
        s = std::clamp(s, 0.0, 1.0);
    return b;
}

QJsonObject tfToJson(const TransferFunction& tf)
{
    QJsonArray points;
    for (const QPointF& p : tf.opacity)
        points.append(QJsonArray{p.x(), p.y()});
    return {{"preset", tf.preset}, {"autoRange", tf.autoRange}, {"min", tf.min},         {"max", tf.max},
            {"log", tf.log},       {"opacity", points},         {"opacityScale", tf.opacityScale}};
}

TransferFunction tfFromJson(const QJsonObject& o)
{
    TransferFunction tf;
    tf.preset = o.value("preset").toString(tf.preset);
    tf.autoRange = o.value("autoRange").toBool(tf.autoRange);
    tf.min = o.value("min").toDouble(tf.min);
    tf.max = o.value("max").toDouble(tf.max);
    tf.log = o.value("log").toBool(tf.log);
    tf.opacityScale = o.value("opacityScale").toDouble(tf.opacityScale);
    std::vector<QPointF> points;
    for (const QJsonValue& v : o.value("opacity").toArray()) {
        const QJsonArray p = v.toArray();
        if (p.size() == 2)
            points.emplace_back(std::clamp(p[0].toDouble(), 0.0, 1.0), std::clamp(p[1].toDouble(), 0.0, 1.0));
    }
    std::sort(points.begin(), points.end(), [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); });
    if (points.size() >= 2) {
        points.front().setX(0.0);
        points.back().setX(1.0);
        tf.opacity = points;
    }
    return tf;
}

} // namespace

QString saveSession(const Session& s, const QString& file)
{
    const QDir base = QFileInfo(file).absoluteDir();
    QJsonObject root{{"format", kFormat}, {"version", kVersion}};
    root["grid"] = pathObject(s.gridPath, base);
    if (!s.dataPath.isEmpty())
        root["datafile"] = pathObject(s.dataPath, base);
    root["run"] = s.run;
    root["coloredVariable"] = s.coloredVariable;
    QJsonArray boxes;
    for (const BoxItem& b : s.boxes)
        boxes.append(boxToJson(b));
    root["boxes"] = boxes;
    root["selectedBox"] = s.selectedBox;
    QJsonObject tfs;
    for (const auto& [name, tf] : s.transferFunctions)
        tfs[name] = tfToJson(tf);
    root["transferFunctions"] = tfs;
    QJsonArray variables;
    for (const QString& v : s.exportVariables)
        variables.append(v);
    root["export"] = QJsonObject{{"folder", s.exportFolder}, {"pattern", s.exportPattern}, {"variables", variables},
                                 {"precision", s.exportFloat64 ? "Float64" : "Float32"}, {"velocity", s.exportVelocity}};
    QJsonArray zones;
    for (const auto& [id, z] : s.zones)
        zones.append(QJsonObject{{"id", id}, {"visible", z.visible}, {"opacity", z.opacity}, {"color", z.color.name()}});
    root["zones"] = zones;
    if (s.camera) {
        const CameraState& c = *s.camera;
        root["camera"] = QJsonObject{{"position", toArray(c.position)}, {"focalPoint", toArray(c.focalPoint)},
                                     {"viewUp", toArray(c.viewUp)},     {"parallel", c.parallel},
                                     {"parallelScale", c.parallelScale}, {"viewAngle", c.viewAngle}};
    }

    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly))
        return out.errorString();
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!out.commit())
        return out.errorString();
    return {};
}

std::optional<Session> loadSession(const QString& file, QString* error)
{
    const auto fail = [&](const QString& message) -> std::optional<Session> {
        if (error)
            *error = message;
        return std::nullopt;
    };
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly))
        return fail(in.errorString());
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(in.readAll(), &parse);
    if (doc.isNull())
        return fail(QObject::tr("not valid JSON: %1").arg(parse.errorString()));
    const QJsonObject root = doc.object();
    if (root.value("format").toString() != kFormat)
        return fail(QObject::tr("not an Extract VTI session"));
    if (root.value("version").toInt() > kVersion)
        return fail(QObject::tr("written by a newer version (format %1)").arg(root.value("version").toInt()));

    const QDir base = QFileInfo(file).absoluteDir();
    Session s;
    s.gridPath = resolvePath(root.value("grid"), base);
    if (s.gridPath.isEmpty())
        return fail(QObject::tr("no grid file in the session"));
    s.dataPath = resolvePath(root.value("datafile"), base);
    s.run = root.value("run").toString();
    s.coloredVariable = root.value("coloredVariable").toString();
    for (const QJsonValue& b : root.value("boxes").toArray())
        s.boxes.push_back(boxFromJson(b.toObject()));
    s.selectedBox = root.value("selectedBox").toInt(-1);
    if (s.selectedBox >= static_cast<int>(s.boxes.size()))
        s.selectedBox = -1;
    const QJsonObject tfs = root.value("transferFunctions").toObject();
    for (auto it = tfs.begin(); it != tfs.end(); ++it)
        s.transferFunctions[it.key()] = tfFromJson(it.value().toObject());
    const QJsonObject ex = root.value("export").toObject();
    s.exportFolder = ex.value("folder").toString();
    s.exportPattern = ex.value("pattern").toString();
    for (const QJsonValue& v : ex.value("variables").toArray())
        s.exportVariables.push_back(v.toString());
    s.exportFloat64 = ex.value("precision").toString() == "Float64";
    s.exportVelocity = ex.value("velocity").toBool(true);
    for (const QJsonValue& v : root.value("zones").toArray()) {
        const QJsonObject z = v.toObject();
        ZoneStyle style;
        style.visible = z.value("visible").toBool(true);
        style.opacity = std::clamp(z.value("opacity").toDouble(1.0), 0.0, 1.0);
        style.color = QColor(z.value("color").toString("#c8c8cd"));
        s.zones[z.value("id").toInt()] = style;
    }
    if (root.contains("camera")) {
        const QJsonObject c = root.value("camera").toObject();
        CameraState cam;
        cam.position = fromArray(c.value("position"), cam.position);
        cam.focalPoint = fromArray(c.value("focalPoint"), cam.focalPoint);
        cam.viewUp = fromArray(c.value("viewUp"), cam.viewUp);
        cam.parallel = c.value("parallel").toBool(true);
        cam.parallelScale = c.value("parallelScale").toDouble(1.0);
        cam.viewAngle = c.value("viewAngle").toDouble(30.0);
        s.camera = cam;
    }
    return s;
}
