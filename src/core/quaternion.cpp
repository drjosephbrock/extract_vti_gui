// Copied from ICBM_gui (Coding/agentic_ai_testing/ICBM_gui/src/mesh/quaternion.cpp), 2026-12-12.
#include "core/quaternion.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

constexpr double kDegree = std::numbers::pi / 180.0;

double tidy(double degrees)
{
    const double r = std::round(degrees * 1e9) / 1e9;
    return r == 0.0 ? 0.0 : r; // no "-0"
}

// `angle` in (-180, 180].
double wrap(double angle)
{
    angle = std::remainder(angle, 360.0);
    return angle <= -180.0 ? angle + 360.0 : angle;
}

// How far apart two angles are on the circle, in [0, 180].
double angleBetween(double a, double b)
{
    return std::abs(wrap(a - b));
}

} // namespace

Quaternion Quaternion::fromAxisAngle(const Vec3& axis, double degrees)
{
    const double length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    if (!(length > 0.0))
        return {};
    const double half = degrees * kDegree / 2.0, s = std::sin(half) / length;
    return {std::cos(half), axis[0] * s, axis[1] * s, axis[2] * s};
}

Quaternion Quaternion::fromMatrix(const Matrix3& r)
{
    // Shepperd's method: divide by the largest of the four candidates for stability.
    const double trace = r[0][0] + r[1][1] + r[2][2];
    Quaternion q;
    if (trace > 0.0) {
        const double s = 2.0 * std::sqrt(1.0 + trace);
        q = {s / 4, (r[2][1] - r[1][2]) / s, (r[0][2] - r[2][0]) / s, (r[1][0] - r[0][1]) / s};
    } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
        const double s = 2.0 * std::sqrt(1.0 + r[0][0] - r[1][1] - r[2][2]);
        q = {(r[2][1] - r[1][2]) / s, s / 4, (r[0][1] + r[1][0]) / s, (r[0][2] + r[2][0]) / s};
    } else if (r[1][1] > r[2][2]) {
        const double s = 2.0 * std::sqrt(1.0 + r[1][1] - r[0][0] - r[2][2]);
        q = {(r[0][2] - r[2][0]) / s, (r[0][1] + r[1][0]) / s, s / 4, (r[1][2] + r[2][1]) / s};
    } else {
        const double s = 2.0 * std::sqrt(1.0 + r[2][2] - r[0][0] - r[1][1]);
        q = {(r[1][0] - r[0][1]) / s, (r[0][2] + r[2][0]) / s, (r[1][2] + r[2][1]) / s, s / 4};
    }
    return q.normalized();
}

Quaternion Quaternion::fromEulerDegrees(const Vec3& d)
{
    return fromAxisAngle({0, 0, 1}, d[2]) * fromAxisAngle({0, 1, 0}, d[1]) * fromAxisAngle({1, 0, 0}, d[0]);
}

Quaternion Quaternion::operator*(const Quaternion& o) const
{
    return {w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y,
            w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w};
}

Quaternion Quaternion::normalized() const
{
    const double n = std::sqrt(w * w + x * x + y * y + z * z);
    return n > 0.0 ? Quaternion{w / n, x / n, y / n, z / n} : Quaternion{};
}

Quaternion::Vec3 Quaternion::rotate(const Vec3& v) const
{
    const Quaternion p = *this * Quaternion{0.0, v[0], v[1], v[2]} * conjugate();
    return {p.x, p.y, p.z};
}

Quaternion::Matrix3 Quaternion::toMatrix() const
{
    const Quaternion q = normalized();
    const double xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const double xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z, wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    return {{{1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy)},
             {2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx)},
             {2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy)}}};
}

Quaternion::Vec3 Quaternion::toEulerDegrees(const Vec3& near) const
{
    // R = Rz(c)·Ry(b)·Rx(a): r20 = -sin b, r21 = cos b sin a, r22 = cos b cos a, r10 = sin c cos b,
    // r00 = cos c cos b.
    const Matrix3 r = toMatrix();
    const double sb = std::clamp(-r[2][0], -1.0, 1.0);
    double a, b = std::asin(sb) / kDegree, c;
    if (std::abs(sb) < 1.0 - 1e-12) {
        a = std::atan2(r[2][1], r[2][2]) / kDegree;
        c = std::atan2(r[1][0], r[0][0]) / kDegree;
    } else {
        // Gimbal lock: only a - c (b = 90) or a + c (b = -90) is defined. Keep c where `near` has
        // it and put the rest in a.
        c = near[2];
        const double sum = std::atan2(-r[1][2], r[1][1]) / kDegree; // a - c or a + c, at c = 0
        a = sb > 0 ? sum + c : sum - c;
    }
    // The other set describing the same rotation: (a + 180, 180 - b, c + 180).
    const Vec3 first{wrap(a), wrap(b), wrap(c)};
    const Vec3 second{wrap(a + 180.0), wrap(180.0 - b), wrap(c + 180.0)};
    auto distance = [&near](const Vec3& e) {
        return angleBetween(e[0], near[0]) + angleBetween(e[1], near[1]) + angleBetween(e[2], near[2]);
    };
    const Vec3& best = distance(second) < distance(first) ? second : first;
    return {tidy(best[0]), tidy(best[1]), tidy(best[2])};
}
