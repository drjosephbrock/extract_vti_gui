#include "app/jobs.h"

#include "extract/export_vti.h"

#include <QFileInfo>
#include <QRegularExpression>

#include <cmath>

namespace jobs {

ExtractionBox previewGeometry(const ExtractionBox& box, int64_t budget)
{
    if (box.numVoxels() <= budget)
        return box;
    const ExtractionBox::Vec3 size = box.size();
    for (int factor = std::max(2, static_cast<int>(std::cbrt(double(box.numVoxels()) / double(budget))));; ++factor) {
        const ExtractionBox coarse = ExtractionBox::around(box.center, size, box.voxelSize * factor, box.orientation);
        if (coarse.numVoxels() <= budget)
            return coarse;
    }
}

std::vector<ComputeOutput> computePreviews(const std::vector<ComputeInput>& boxes, const us3d::Grid& grid,
                                           const OutsideTest& outside, const us3d::DataFile& data,
                                           const std::string& run, int variable, const std::atomic<bool>& cancel,
                                           const Progress& progress)
{
    std::vector<ComputeOutput> out;
    for (size_t i = 0; i < boxes.size() && !cancel; ++i) {
        const ComputeInput& in = boxes[i];
        const ExtractionBox shown = previewGeometry(in.geometry);
        std::shared_ptr<const Extraction> e = in.extraction;
        if (!e || !sameGeometry(e->box, shown)) {
            const auto sub = [&](double p) {
                if (progress)
                    progress((double(i) + 0.9 * p) / double(boxes.size()));
            };
            e = std::make_shared<const Extraction>(prepareExtraction(shown, grid.centroids, outside, sub));
        }
        if (cancel)
            break;
        const std::vector<double> v = sampleVariable(*e, data.gather(run, variable, e->bins.cells));
        ComputeOutput o;
        o.id = in.id;
        o.geometry = in.geometry;
        o.preview.extraction = e;
        o.preview.values.assign(v.begin(), v.end());
        o.preview.variable = variable;
        o.preview.stale = false;
        out.push_back(std::move(o));
        if (progress)
            progress(double(i + 1) / double(boxes.size()));
    }
    return out;
}

QString exportFileName(const QString& pattern, const QString& box, const QString& datafile, const QString& run)
{
    QString name = pattern;
    name.replace(QStringLiteral("{box}"), box);
    name.replace(QStringLiteral("{data}"), QFileInfo(datafile).completeBaseName());
    name.replace(QStringLiteral("{run}"), run);
    static const QRegularExpression unsafe(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    name.replace(unsafe, QStringLiteral("_"));
    if (!name.endsWith(QStringLiteral(".vti"), Qt::CaseInsensitive))
        name += QStringLiteral(".vti");
    return name;
}

void exportBoxes(const std::vector<ExportInput>& boxes, const us3d::Grid& grid, const OutsideTest& outside,
                 const us3d::DataFile& data, const std::string& run, const std::vector<int>& variables, bool float64,
                 bool velocity, const std::atomic<bool>& cancel, const Progress& progress)
{
    extract::ExportSettings settings;
    settings.run = run;
    settings.variables = variables;
    if (settings.variables.empty()) // empty = all (Project::ExportSettings)
        for (int v = 0; v < static_cast<int>(data.variables().size()); ++v)
            settings.variables.push_back(v);
    settings.precision = float64 ? extract::Precision::Float64 : extract::Precision::Float32;
    settings.velocity = velocity;
    for (size_t i = 0; i < boxes.size() && !cancel; ++i) {
        const ExportInput& in = boxes[i];
        std::shared_ptr<const Extraction> e = in.extraction;
        if (!e || !sameGeometry(e->box, in.geometry)) {
            const auto sub = [&](double p) {
                if (progress)
                    progress((double(i) + 0.8 * p) / double(boxes.size()));
            };
            e = std::make_shared<const Extraction>(prepareExtraction(in.geometry, grid.centroids, outside, sub));
        }
        if (cancel)
            break;
        extract::exportVti(in.file.toStdString(), *e, data, settings);
        if (progress)
            progress(double(i + 1) / double(boxes.size()));
    }
}

} // namespace jobs
