# Extract VTI: design spec (v1)

Drafted 2026-12-12 from a design interview. Terms are defined in `../CONTEXT.md`; each decision's
reasoning is in `adr/`. Deferred work is in `TODO.md`.

## Purpose
Load a US3D **grid file** and a **datafile**, place **extraction boxes** anywhere in the domain,
sample the solution inside each box onto a uniform **VTI image**, preview it in the viewport as
slices or a volume rendering with adjustable opacity, and export it for ParaView.

## Workflow
1. **Open Grid...** (`grid.h5`): reads the zone table, boundary faces and their nodes, and the
   cell centroids (`/xce`, or computed from `/ifn` face centres, ADR 0015). The boundary surfaces
   appear in the viewport, coloured by zone.
2. **Open Datafile...** (`data.h5`), changeable at any time; pick the **run** if there are several.
   The datafile's `interior` must have nc + ng rows (cells, then ghost cells; only cells are binned). Its `svnames` fill the variable checklist.
3. **New Box**: around selected zones, around everything visible, or typed (ADR 0014). Edit with
   the gizmo or the box editor. Voxel size per box, cubic, Suggest button (ADR 0007).
4. **Compute** (ADR 0008): bins every stale box on a worker thread; previews appear.
5. Pick the coloured variable; switch boxes between **Slices** (default) and **Volume**; shape the
   transfer function (ADR 0009).
6. **Export...** (ADR 0010): one VTI per box for the current datafile and run.
7. **Save Session** (`.evti`) to come back later or reuse the boxes on another run (ADR 0011).

## Algorithm (per box)  (ADR 0002, 0003, 0004)
1. Transform each centroid (held in memory since load) into the box frame,
   `x_local = R^T (x - origin)`; keep those inside as (cell index, voxel index) pairs. This map is
   cached until the box changes.
2. Read the selected variables for the cached cells; each voxel = unweighted mean of its centroids.
   `mask = 1` (binned).
3. Classify every empty voxel's centre by the closest point on the boundary (all zones,
   triangulated; BVH) and that point's angle-weighted pseudo-normal: behind it means **outside**
   (`mask = 0`, NaN in every variable), otherwise a hole.
4. Fill holes in layers: each pass, a hole with at least one filled 26-neighbour takes their mean
   (earlier passes' values only). `mask = 2`. Outside voxels are never filled or used.

## VTI image  (ADR 0001, 0005, 0006)
C++ port (`src/vti/`) of the `docs/vti_writer.f90` format, extended:
- `<VTKFile type="ImageData" version="1.0" byte_order=host header_type="UInt64">`
- `<ImageData WholeExtent="0 nx 0 ny 0 nz" Origin=box min corner (world) Spacing="h h h"
  Direction=row-major 3x3 (columns = box axes), omitted when the identity>`
- `<CellData>`: one Float32 (or Float64) array per selected variable, `velocity` (3 components)
  when u, v, w exist, and `mask` (Int8: 0 outside, 1 binned, 2 filled).
- `<AppendedData encoding="raw">` `_` then per array `[UInt64 bytes][values, i fastest]`;
  each `offset` is its block's position after `_`.

## Main window
- **Toolbar** (as L3Dv2's main toolbar: fixed, icons only at 24 px, tooltips "What it does (key)"):
  Open Grid, Open Datafile, run combo, coloured variable combo, New Box, Compute, Compute Selected,
  Cancel, Export, Fit All, Align, Box Outlines. Icons are SVGs in L3Dv2's style (saturated fills
  over black outlines; `currentColor` parts follow the light/dark palette and re-tint on a switch).
- **Viewport** (VTK, ICBM-style mouse bindings): boundary surfaces (per-zone show/hide and opacity),
  box outlines, previews, the gizmo.
- **Docks:** zone list (Show Selected Only / Show All buttons and right-click menu: show just the
  selected rows, or every zone; the selection is kept); box editor; variable checklist; transfer-function editor (histogram,
  opacity curve, colour-map preset, range with log option, opacity scale).
- **Status bar:** hover readout (zone or box), Compute/Export progress with Cancel.

### Shortcuts and view options (Ctrl is Cmd on macOS)
- Fit All: Ctrl+F. Align to Closest Axis: Ctrl+A (view direction and view-up snap to the
  nearest world axes; focal point and distance kept). Reset View: Ctrl+0. Perspective: P.
  Box Outlines: O (toggles every box's outline and the gizmo with them; previews stay). Per box,
  the box editor's Outline checkbox does the same for that box alone (saved in sessions as
  `"outline"`, default true), and Visible hides the whole box, preview included; either hides
  the gizmo when the box is selected.
- Sessions: Open Ctrl+O, Save Ctrl+S, Save As Shift+Ctrl+S; Open Grid Shift+Ctrl+G, Open
  Datafile Shift+Ctrl+O; New Box Ctrl+B; Compute Ctrl+R (Selected: Shift+Ctrl+R); Export Ctrl+E.
- Preferences (Cmd+, on macOS, in the application menu; Ctrl+, in Edit on Linux), laid out as
  L3Dv2's: a Colours tab with Theme (Custom, Gray (default), Dark, Sky, Paper: L3Dv2's colours),
  Background gradient (L3Dv2's eight: top to bottom, left to right, two diagonals, four from a
  corner; drawn as a texture), the two background colours, Under the cursor (cyan) and Selected
  (yellow) box-outline colours. OK, Cancel, Apply, Reset (to the defaults). Overlay text (legend,
  axes labels) turns light on dark backgrounds. Stored per user in QSettings under L3Dv2's keys
  (`preferences/colors/...`), not in sessions; so is the outline toggle.

## Non-goals for v1
Extrapolation outside the domain, symmetry mirroring, derived quantities, series export,
Python scripting, volume-weighted binning, exact volume centroids: see `TODO.md`.

## Code so far
- `src/vti/vti_writer.{h,cpp}`: `vti::writeCellData` (ADR 0001, 0005, 0006).
- `src/us3d/us3d_grid.{h,cpp}`: `us3d::readGrid` -> zones, boundary faces (compact nodes,
  fluid-side unit normals, centres, cells), centroids (`/xce` or face-centre means).
- `src/us3d/us3d_data.{h,cpp}`: `us3d::DataFile` -> variables, runs, `checkMatches`,
  `readCells`, `gather` (sorted cells, blockwise).
- `src/core/`: `ExtractionBox` (+ `quaternion` from ICBM_gui), `binning`, `OutsideTest`, `fill`,
  `extraction` (`prepareExtraction`, `sampleVariable`). No Qt, VTK or HDF5.
- `src/extract/export_vti.{h,cpp}`: `extract::exportVti` -> one VTI per box (variables, velocity, mask).
- `src/app/` (Qt Core, no VTK): `Project` (session state, signals, `QUndoStack`: ADR 0011),
  `jobs` (`computePreviews`, `exportBoxes`, `previewGeometry` under the 256^3 budget,
  `exportFileName`), `colormaps` (presets).
- `src/gui/`: `MainWindow` (toolbar, menus, docks, one worker job at a time via QtConcurrent with
  progress and Cancel), `Viewport` (zones, outlines, slices/volume previews, scalar bar, gizmo,
  double-click picking), `ZonePanel`, `BoxPanel` (live box editor), `TransferFunctionPanel`
  (preset, range, log, opacity curve over a histogram, opacity scale), `NewBoxDialog`,
  `ExportDialog`; `transform_gizmo` from ICBM_gui, `interactor_style` and `action_icons` from
  solver_set_bcs; `self_test`.
- App: `extract_vti_gui [grid.h5 [data.h5]]`; `--selftest grid data out_dir` (see ADR 0011).
- Tests: `vti_writer`, `vti_readback`, `us3d_io` (hand-made two-cube grid), `us3d_example`,
  `core` (exact ground truths), `extract_example` (sphere case end to end; writes
  `build/example_sphere.vti`), `gui_selftest` (needs a desktop session; screenshots in
  `build/gui_selftest`). The example tests are skipped without `example/`.
- `src/app/session.{h,cpp}`: `.evti` JSON read/write (ADR 0011); `src/gui/preferences.{h,cpp}`:
  Preferences (background theme and gradient, hover/selection colours) in QSettings.
- Not yet: the scripted test driver (mouse replay), undoable selection.

## Build and layout  (ADR 0013)
macOS first, platform-neutral CMake; C++20, Qt 6.7+, VTK 9, HDF5. `src/{core,us3d,vti,gui}`,
`tests/` (ctest), code copied from ICBM_gui and solver_set_bcs with source comments.

## Test data
`example/` holds a real case: `grid.h5` (nc 451 380, ng 31 752, no `/xce`; zones inflow, outflow,
wall), `data.h5` (one run, 9 variables incl. u, v, w), `conn.h5` (unused). Unit tests use tiny
generated files; the example is for manual and GUI-script checks.

## Open
- Typical/largest grid sizes and target RAM (ADR 0012 is "proposed" until known).
