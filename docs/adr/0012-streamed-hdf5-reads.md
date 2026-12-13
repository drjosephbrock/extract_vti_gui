# 0012. Centroids and variables are streamed from HDF5 in chunks

Date: 2026-12-12. Status: proposed (grid sizes not yet given; this choice works for any size).

## Decision
Compute reads each selected variable's column in hyperslab chunks (default 1 M rows)
and bins as it goes; nothing of size nc stays in memory. What is cached per box is only the
centroids that fell inside it, as (cell index, voxel index) pairs, so a new datafile, run or
variable selection re-reads only those cells' values (a point selection, or chunks covering them).

The boundary faces (ADR 0004) and their nodes are read once on load, like `solver_set_bcs`.

## Consequences
- Memory scales with the boxes, not the grid; a 200 M-cell grid needs no more RAM than its boxes.
- Each Compute of a moved box re-reads `/xce` (3 doubles per cell): I/O bound, a few seconds for
  hundreds of millions of cells on a local SSD.
- ~~Grids without `/xce` are rejected.~~ Amended 2026-12-12: the example grid has no `/xce`, so
  centroids must be computed on load (ADR 0015) and are then held in memory (nc x 3 doubles,
  10 MB for the example) rather than streamed from the file.
