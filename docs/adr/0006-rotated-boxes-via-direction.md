# 0006. Extraction boxes can be rotated; the VTI image carries a Direction matrix

Date: 2026-12-12. Status: accepted.

## Context
The ICBM gizmo moves, resizes and rotates boxes. VTK ImageData in the `vti_writer.f90` spec is
axis-aligned (Origin + Spacing only). Options: axis-aligned boxes only; rotated boxes written
with ImageData's `Direction` attribute; or rotated boxes written in box-local coordinates with
the transform in a sidecar file.

## Decision (user, 2026-12-12)
Boxes can be rotated. The writer adds `Direction="r11 r12 r13 r21 r22 r23 r31 r32 r33"` (row-major
3x3 rotation; columns = the box's local x, y, z axes in world coordinates) to `<ImageData>`.
`Origin` is the world position of the box's local min corner; `Spacing` is along the box's axes.
~~Unrotated boxes write the identity.~~ Amended 2026-12-12 (implementation): the attribute is
written only when the matrix isn't exactly the identity. VTK's default is the identity, so the
meaning is the same, and an unrotated single-array file stays byte-identical to the Fortran
spec's output, which `tests/test_vti_writer.cpp` checks.

Inside the app a box's orientation is a quaternion; the gizmo composes turns with it as in
ICBM_gui (`src/mesh/quaternion.h`), so there is no gimbal lock. Binning (ADR 0002)
transforms each centroid into the box's frame: x_local = R^T (x - origin).

## Consequences
- Needs a reader that honours `Direction` (VTK 9 / recent ParaView). Older readers ignore
  it and show the box unrotated at its origin.
- The writer extends the Fortran spec by one attribute.
