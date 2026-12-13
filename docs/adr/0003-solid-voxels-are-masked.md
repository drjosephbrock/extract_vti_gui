# 0003. Voxels outside the fluid are masked, not filled

Date: 2026-12-12. Status: accepted.

## Context
Binning (ADR 0002) leaves voxels inside a solid body empty, and the fill would flood them with
near-wall values, so the body would render as fluid. Options: fill everything; mask solids by
an inside/outside test against the grid's wall boundaries; or fill everything and export a
provenance array for thresholding in ParaView.

## Decision (user, 2026-12-12)
Classify each empty voxel before the fill. Voxels **outside** the fluid domain are never filled
and never used as fill neighbours.

Amended 2026-12-12 (user): this covers every voxel outside the US3D domain, inside a body or
past the far field alike; nothing is extrapolated for now (TODO in `docs/TODO.md`).

Every VTI image also gets an `Int8` cell array `mask`: `0` outside, `1` binned, `2` filled.
`0` also marks the rare inside voxel no fill pass reaches (cut off from every binned voxel by
outside voxels or the box's edge): it has no value either.
(Value `3` is reserved for extrapolated voxels if extrapolation is added.)

Outside voxels hold NaN in every variable (variables are written as floats). Chosen as the default
because ParaView and VTK volume mappers treat NaN as "no data"; revisit if a fixed value is wanted.

## Consequences
- The volume rendering shows bodies as clean cut-outs (NaN / mask 0 at zero opacity).
- Needs the grid's boundary faces and their zones, not only `/xce`.
- How a voxel is classified as outside: ADR 0004.
