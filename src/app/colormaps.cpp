#include "app/colormaps.h"

#include <algorithm>

namespace colormaps {

QStringList names()
{
    return {QStringLiteral("Cool to Warm"), QStringLiteral("Viridis"), QStringLiteral("Plasma"),
            QStringLiteral("Jet"), QStringLiteral("Grayscale")};
}

std::vector<Stop> stops(const QString& name)
{
    if (name == QLatin1String("Viridis"))
        return {{0.0, 0.267, 0.005, 0.329}, {0.25, 0.229, 0.322, 0.546}, {0.5, 0.128, 0.567, 0.551},
                {0.75, 0.369, 0.789, 0.383}, {1.0, 0.993, 0.906, 0.144}};
    if (name == QLatin1String("Plasma"))
        return {{0.0, 0.050, 0.030, 0.528}, {0.25, 0.494, 0.012, 0.658}, {0.5, 0.798, 0.280, 0.470},
                {0.75, 0.973, 0.585, 0.254}, {1.0, 0.940, 0.975, 0.131}};
    if (name == QLatin1String("Jet"))
        return {{0.0, 0.0, 0.0, 0.5}, {0.11, 0.0, 0.0, 1.0}, {0.36, 0.0, 1.0, 1.0},
                {0.62, 1.0, 1.0, 0.0}, {0.87, 1.0, 0.0, 0.0}, {1.0, 0.5, 0.0, 0.0}};
    if (name == QLatin1String("Grayscale"))
        return {{0.0, 0.0, 0.0, 0.0}, {1.0, 1.0, 1.0, 1.0}};
    // Cool to Warm (Moreland), ParaView's default.
    return {{0.0, 0.230, 0.299, 0.754}, {0.5, 0.865, 0.865, 0.865}, {1.0, 0.706, 0.016, 0.150}};
}

bool isDiverging(const QString& name)
{
    return !names().contains(name) || name == QLatin1String("Cool to Warm");
}

QColor colorAt(const QString& name, double x)
{
    const std::vector<Stop> s = stops(name);
    x = std::clamp(x, 0.0, 1.0);
    size_t i = 1;
    while (i + 1 < s.size() && s[i].x < x)
        ++i;
    const Stop& a = s[i - 1];
    const Stop& b = s[i];
    const double t = b.x > a.x ? (x - a.x) / (b.x - a.x) : 0.0;
    return QColor::fromRgbF(float(a.r + t * (b.r - a.r)), float(a.g + t * (b.g - a.g)), float(a.b + t * (b.b - a.b)));
}

} // namespace colormaps
