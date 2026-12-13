# 0015. Cell centroids come from `/xce`, else from the mean of each cell's face centres

Date: 2026-12-12. Status: accepted.

## Context
Binning (ADR 0002) needs one point per cell. `example/grid.h5` has no `/xce`. Options: the mean
of each cell's face centres from `/ifn` + `/xcn` (grid file only); the mean of its nodes from
`conn.h5` `/ien` (a third file); exact volume centroids by splitting cells into tetrahedra.

## Decision (user, 2026-12-12)
Use `/xce` when the grid has it. Otherwise compute centroids on load in one pass over `/ifn`
(read in chunks): each face's centre (the mean of its nodes) is added to its left cell and, if the
right cell is a real cell (index <= nc), to that one too; a cell's centroid is the mean of its face
centres. Held in memory, nc x 3 doubles.

## Consequences
- Only `grid.h5` is needed; `conn.h5` is never read (the example test uses it, as an
  independent check).
- `/xcn` is read whole while centroids and the boundary are built (nn x 3 doubles), then freed.
- On the example (451 k cells, 1.3 M faces) the whole read takes about 0.04 s; every centroid lies
  within 0.25 of its cell's size (largest node distance) of the cell's node mean.
- The face-centre mean is not the exact volume centroid (it is biased on stretched or
  irregular cells), which is harmless while voxels are larger than cells.
- Exact centroids are a TODO, paired with volume-weighted binning: both need the same
  tetrahedral decomposition.
