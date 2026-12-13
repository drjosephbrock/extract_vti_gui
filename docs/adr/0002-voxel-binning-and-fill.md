# 0002. Voxel values by binning cell centroids, then filling empty voxels

Date: 2026-12-12. Status: accepted.

## Context
US3D data is one value per cell on an unstructured polyhedral grid; a VTI image needs one value
per voxel. Considered: point-in-cell lookup at voxel centres (piecewise constant or with a
least-squares gradient), node averaging + probing, nearest cell centre (k-d tree), and
volume-overlap averaging.

## Decision (user, 2026-12-12)
1. **Bin:** loop over the US3D cell centroids (`/xce`); for each one inside the box, find its
   voxel (transform into the box's frame, floor by the spacing) and accumulate the value.
   A voxel's value is the mean of the centroids in it.
2. **Fill:** voxels with no centroid are filled by averaging their filled neighbours,
   repeated outward until every voxel has a value. Details (user, 2026-12-12): the fill grows
   in **layers**: each pass gives every empty inside voxel with at least one filled
   **26-neighbour** the mean of those neighbours, using only values from earlier passes, so the
   result doesn't depend on visiting order. Outside voxels (ADR 0003, 0004) are skipped and never
   count as neighbours. The binned mean is **unweighted** (volume weighting is a TODO).
3. ~~Extrapolate: voxels outside the US3D domain are filled the same way.~~
   **Amended 2026-12-12 (user):** voxels outside the US3D domain stay empty for now (ADR 0004).
   Extrapolation is a TODO.

## Implementation notes (2026-12-12)
- Voxels are half-open: a centroid on a voxel's min face is in it; on the box's max face, outside.
- Only **empty** voxels are classified (ADR 0004). A binned voxel straddling a wall keeps its fluid
  cells' mean even when its centre is inside the body (355 such voxels in the example's box A).
- The fill is planned once per box geometry (a breadth-first pass number per voxel) and applied to
  each variable: a voxel in pass p averages its neighbours from passes < p.
- Code: `src/core/binning`, `fill`, `extraction` (`prepareExtraction`, `sampleVariable`);
  `src/extract/export_vti` writes the image.

## Consequences
- No cell connectivity, point location or polyhedron geometry is needed: one O(nc) pass per box.
- The centroid-to-voxel map depends only on the grid and the box, so it can be cached and a new
  datafile or run re-binned without repeating the geometry work.
- Where the grid is finer than the voxels, a voxel averages many cells (low-pass, no aliasing);
  where it is coarser, most voxels come from the fill, which acts like a smooth
  nearest-neighbour spread rather than a reconstruction.
- Binning alone cannot tell an empty fluid voxel from one outside the domain (inside a body or
  past the far field); ADR 0003 and 0004 settle that.
