# 0004. An empty voxel is outside the domain if it lies behind its nearest boundary face

Date: 2026-12-12. Status: accepted.

## Context
ADR 0003 needs every empty voxel classified as inside the fluid (fill it) or outside (leave it
empty). A ray-parity or winding-number test against the wall faces fails on open surfaces, such
as half-models cut by a symmetry plane, where the wall surface ends at the plane.

## Decision
Build a k-d tree of the boundary face centroids (every boundary zone in `/ifn`). Each face's
normal points into the fluid: towards the centroid of the one real cell it bounds.
(Amended 2026-12-12: the example grid puts that cell in the *right* column, `/ifn` column 7, with
0 in the left; other files may differ, so `us3d::readGrid` orients every boundary normal by the
cell centroid instead of trusting a column. `test_us3d_example` checks every normal of the
example against the cell's node mean from `conn.h5`.) An empty voxel's centre is
**outside** if it lies behind the nearest boundary face; otherwise it is an ordinary hole and is filled.
Near sharp concave edges, where the nearest face can give the wrong side, use the angle-weighted
vertex/edge pseudo-normal (the usual signed-distance fix).

The zone's type does not matter while every outside voxel is treated the same (ADR 0003 amendment).

## Implementation (2026-12-12)
Refined while building it: all boundary zones together form the closed boundary of the fluid
domain, so the exact signed-distance sign test applies. `OutsideTest` (`src/core/outside_test.h`)
splits quads into triangles, finds the **closest point on the boundary** (not the nearest face
centroid) with a bounding-volume hierarchy, and takes the sign from the angle-weighted
pseudo-normal of the feature that point lies on: the face's normal, an edge's (sum of its two
faces'), or a vertex's (angle-weighted sum). Empty voxels are classified by their centre on all
threads. `test_core` checks it against exact answers for cube-built shapes and a 14° knife-edge
wedge; with plain face normals the wedge check fails. On the example, every empty voxel centre
inside the sphere (beyond its facets) is outside, every one past x = 15 too.

## Consequences
- Works on open and half-model grids with no extra input from the user.
- Telling solid from beyond-the-far-field later (for extrapolation or mirroring) only needs the
  zone of the same nearest face: no new geometry.
