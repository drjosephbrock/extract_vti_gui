# extract_vti: domain glossary

A Qt + VTK desktop tool that loads a US3D grid and a solution datafile, lets the user place
boxes in the domain, samples the solution inside each box onto a uniform image, previews it as a
volume rendering and exports it as a VTK ImageData (`.vti`) file.

Sibling apps: `ICBM_gui` (boxes, transform gizmo) and `solver_set_bcs` (US3D `grid.h5` I/O).
Same stack: C++20, Qt >= 6.7 widgets, VTK 9 (`QVTKOpenGLNativeWidget`), HDF5 C library, CMake >= 3.28.

## Terms

- **Grid file:** a US3D `grid.h5`. Node coordinates `/xcn`, face table `/ifn` (faces x 8), cell
  types `/iet`, zones `/zones/zdefs` + `/zones/znames`, counts nn/nf/nc/ng as attributes of
  `/info/grid`. Cell centres `/xce` may be absent (as in `example/grid.h5`; then ADR 0015). Loaded once per session.
- **Connectivity file:** `conn.h5` beside the grid (`/ien` cell-to-nodes, `/ief`, `/iee`, `/ife`).
- **Datafile:** a US3D solution file (`data.h5`) on the loaded grid. Cell-centred values at
  `/solution/<run>/interior` ((nc + ng) x nsv: cells, then ghost cells), variable names at
  `/info/solver/svnames`. The user can
  swap it at any time without reloading the grid.
- **Run:** one solution in a datafile, `/solution/run_<n>`. The user picks one when there are several.
- **VTI image:** the output. A VTK XML ImageData file, cell data, appended raw binary with a
  UInt64 header. Its format is specified by `docs/vti_writer.f90` (see ADR 0001).
- **Extraction box:** a box the user places in the domain (move/rotate/resize with the gizmo).
  Each one produces one VTI image. May be rotated; its orientation is written as the image's
  `Direction` (ADR 0006).
- **Voxel:** one cell of a VTI image. Its value comes from binning or from the fill.
- **Binning:** assigning each US3D cell centroid that lies inside an extraction box to the voxel
  containing it; a voxel's value is the mean of its centroids (ADR 0002).
- **Empty voxel:** a voxel no centroid fell into.
- **Fill:** giving empty voxels values by repeatedly averaging their filled neighbours, outward
  until none are empty. Only voxels inside the US3D domain are filled.
- **Outside voxel:** an empty voxel outside the US3D domain, inside a solid body or past the far
  field. Never filled; NaN in every variable (ADR 0003). *Avoid* "solid voxel": the two cases are
  not told apart (yet).
- **mask:** the `Int8` array in every VTI image: 0 no value (outside, or unreachable by the fill),
  1 binned, 2 filled (3 reserved for extrapolated).
- **Extraction:** everything about a box that depends only on the grid and its geometry: the bin
  map, the mask, the fill plan. Prepared by Compute; reused for every datafile, run and variable.
- **Variable:** one of the datafile's solution variables (`svnames`). Each selected one becomes a
  cell array of the same name in the VTI image (ADR 0005).
- **velocity:** the 3-component array built from u, v, w when the datafile has them.
- **Voxel size:** the edge length h of a box's cubic voxels; one per box (ADR 0007). A box's
  extent is always a whole number of voxels.
- **Preview:** a box's volume rendering in the viewport, from its last Compute. Possibly at a
  coarser voxel size than the export.
- **Stale:** a box whose preview no longer matches its settings or the datafile; cleared by
  **Compute** (ADR 0008).
- **Display mode:** how a box's preview is drawn: **Slices** (default; three planes along the
  box's axes) or **Volume** (volume rendering with the transfer function) (ADR 0009).
- **Transfer function:** a variable's colour map, data range and opacity curve; one per variable,
  shared by all boxes.
- **Session:** a `.evti` JSON file holding the grid file, datafile, run, boxes, variable
  selection, transfer functions, export settings and camera (ADR 0011).
- **Ghost cell:** one per boundary face (ng of them), stored after the nc real cells in a
  datafile's `interior`: row nc + k belongs to boundary face k in `/ifn` order. Holds the BC's
  image of the cell beside it (e.g. -u at a no-slip wall). Never binned.
- **Fluid side:** the side of a boundary face where its one real cell is; its normal points there.
- **Centroid:** a cell's representative point, the one binned into a voxel.
