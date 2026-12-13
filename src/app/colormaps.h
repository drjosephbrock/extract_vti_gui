#pragma once

#include <QColor>
#include <QString>
#include <QStringList>

#include <vector>

// Colour-map presets for the transfer functions (ADR 0009): stops at x in 0..1.
namespace colormaps {

struct Stop {
    double x, r, g, b; // r, g, b in 0..1
};

QStringList names(); // "Cool to Warm" first: the default
std::vector<Stop> stops(const QString& name);
bool isDiverging(const QString& name); // interpolate in VTK's diverging colour space
QColor colorAt(const QString& name, double x); // linear in RGB (for UI swatches)

} // namespace colormaps
