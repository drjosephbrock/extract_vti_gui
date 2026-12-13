// Copied from ICBM_gui (Coding/agentic_ai_testing/ICBM_gui/src/mesh/quaternion.h), 2026-12-12.
#pragma once

#include <array>

// Unit quaternions for orientations (refinement boxes, the camera): composing rotations this way
// has no gimbal lock, unlike adding Euler angles. Plain C++; the GUI's VTK code uses it
// too. Angles in degrees, vectors as std::array<double, 3>.
struct Quaternion {
    using Vec3 = std::array<double, 3>;
    using Matrix3 = std::array<std::array<double, 3>, 3>; // row-major

    double w = 1.0, x = 0.0, y = 0.0, z = 0.0;

    static Quaternion fromAxisAngle(const Vec3& axis, double degrees); // axis need not be unit
    static Quaternion fromMatrix(const Matrix3& r);                    // r: a rotation matrix
    // Box rotation angles (box_geometry: degrees about world X, then Y, then Z; R = Rz·Ry·Rx).
    static Quaternion fromEulerDegrees(const Vec3& degrees);

    Quaternion operator*(const Quaternion& o) const; // `*this` after `o`
    Quaternion conjugate() const { return {w, -x, -y, -z}; }
    Quaternion normalized() const;
    Vec3 rotate(const Vec3& v) const;
    Matrix3 toMatrix() const;
    // Euler angles (as fromEulerDegrees takes them, each in (-180, 180]) for this orientation.
    // Every orientation has two such sets (and a whole family at Y = ±90°); this returns the one
    // closest to `near` on the circle, so a sequence of small rotations doesn't flip between them.
    // Rounded to 1e-9 degrees so round trips don't leave noise in recorded scripts.
    Vec3 toEulerDegrees(const Vec3& near = {}) const;
};
