# Extract VTI

Extract VTI is a desktop tool for pulling 3-D regions out of a **US3D** solution. Load a grid and a
solution datafile, then drop boxes anywhere in the domain. Each box's data is resampled onto a
uniform voxel image that you can inspect in the viewport as slices or as a volume with adjustable
opacity. Export it as a VTK ImageData file (`.vti`) for ParaView or your own scripts.

![The main window: zones and the box editor on the left, a box's slices and the gizmo in the viewport, the transfer function on the right](docs/images/window.png)

It is built with C++20, Qt 6 and VTK 9, alongside its sibling apps **ICBM_gui** (boxes, transform
gizmo) and **solver_set_bcs** (US3D grid I/O).

---

## Contents

- [What it does](#what-it-does)
- [How a box becomes an image](#how-a-box-becomes-an-image)
- [Building](#building)
- [Using it](#using-it)
- [The exported VTI file](#the-exported-vti-file)
- [Sessions](#sessions)
- [Preferences](#preferences)
- [Keyboard and mouse](#keyboard-and-mouse)
- [Tests](#tests)
- [Project layout](#project-layout)
- [Design documents](#design-documents)
- [Limitations and plans](#limitations-and-plans)

---

## What it does

1. **Open a grid** (`grid.h5`). The boundary zones appear in the viewport (walls are shown by default).
2. **Open a datafile** (`data.h5`) on that grid. Switch datafiles or runs at any time without
   reloading the grid.
3. **Make boxes.** You can put a box around the selected zones, around everything visible, or
   type a centre and size. Move, rotate and resize it with the gizmo or the box editor. Boxes
   can be rotated, and each has its own cubic voxel size, with a **Suggest** button that matches
   the grid's density.
4. **Compute.** Every visible box that's out of date is resampled in the background, and its
   preview appears. Nothing is recomputed behind your back: an edited box is marked *stale* and
   keeps its faded preview until the next Compute.
5. **Look at it.** Pick the variable to colour by. Show each box as three slices or as a volume,
   and shape the colour map and opacity curve.
6. **Export.** Each box is written as one `.vti` file with every chosen variable, a `velocity`
   vector and a `mask`.

| Slices (default) | Volume rendering |
|:---:|:---:|
| ![Slices through a box around the sphere, coloured by temperature](docs/images/slices.png) | ![The same box as a volume rendering, the sphere masked out](docs/images/volume.png) |
| Three planes through the box. Voxels with no value (inside the body) are left out. | Ray-cast volume. The opacity curve and scale set how dense it looks. |

The pictures above use the example case: a unit sphere in a 30 × 30 × 30 far-field cube with
451,380 cells, coloured by temperature `T`.

---

## How a box becomes an image

US3D stores one value per cell, on an unstructured grid. A VTI image needs one value per voxel
on a regular lattice. The conversion takes three steps:

![1. cell centroids and the box's voxels; 2. each voxel takes the mean of the centroids inside it; 3. empty voxels in the fluid are filled from their neighbours, and those inside the body are marked as having no value](docs/images/algorithm.png)

1. **Binning.** Each cell centroid that lies inside the box (in the box's own, possibly rotated,
   frame) goes to the voxel that contains it. A voxel's value is the mean of its centroids. The
   centroid-to-voxel map is cached, so switching variables or runs only re-reads the data.
2. **Fill.** Voxels that no centroid fell into are filled layer by layer from the average of
   neighbours that already have values. This happens where voxels are finer than the grid.
3. **Mask.** An empty voxel whose centre is outside the fluid gets no value and `mask = 0`. That
   covers voxels inside a body or past the far field. The test uses the nearest point on the
   boundary surface and its pseudo-normal, with a BVH over the boundary triangles.

Every voxel's `mask` records where its value came from: `0` no value, `1` binned, `2` filled.
Here is the middle slice of a real export, read back with nothing but numpy:

![A slice of an exported file: temperature with the sphere blank, and the mask showing binned, filled and no-value voxels](docs/images/export.png)

Cell centroids come from `/xce` when the grid has it. Otherwise they're computed while the grid
loads, as the mean of each cell's face centres. The details are in
[`docs/spec.md`](docs/spec.md) and ADRs [0002](docs/adr/0002-voxel-binning-and-fill.md),
[0003](docs/adr/0003-solid-voxels-are-masked.md),
[0004](docs/adr/0004-outside-test-by-nearest-boundary-face.md) and
[0015](docs/adr/0015-centroids-from-face-centres.md).

---

## Building

**Requirements:** a C++20 compiler, CMake ≥ 3.28, Ninja (optional), Qt ≥ 6.7 (Widgets,
OpenGLWidgets, Svg, Concurrent), VTK 9 (with GUISupportQt and RenderingVolumeOpenGL2) and the HDF5
C library. macOS is the primary platform; Linux should work.

On macOS with Homebrew:

```sh
brew install cmake ninja qt vtk hdf5
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build build
```

This builds `build/extract_vti_gui.app` and the tests, optimised (Release) unless you pass
`-DCMAKE_BUILD_TYPE=Debug`; a debug build extracts several times slower. If Qt, VTK or HDF5 aren't on a standard
prefix, pass `-DQt6_DIR=…`, `-DVTK_DIR=…` or `-DHDF5_ROOT=…`. To build only the libraries and
their tests, without Qt or the GUI, use `-DEVTI_BUILD_GUI=OFF`.

---

## Using it

```sh
open build/extract_vti_gui.app                                    # or:
build/extract_vti_gui.app/Contents/MacOS/extract_vti_gui grid.h5 data.h5
build/extract_vti_gui.app/Contents/MacOS/extract_vti_gui my_case.evti
```

**Zones** (top left): show or hide each boundary zone, and set its opacity and colour. Select one
or more rows (Cmd/Ctrl-click or Shift-click) and press **Show Selected Only** to show just those
and hide the rest; **Show All** brings every zone back. Both are also on the table's right-click
menu. The selected rows are also what *New Box › Around the selected zones* uses.

**Boxes** (bottom left): the list marks boxes that need a Compute as *(stale)*. The editor below it
edits the selected box:

- **Geometry:** centre, size and rotation (Euler angles).
- **Voxel size**, with **Suggest**.
- **Output:** the voxel count and the expected file size.
- **Display:** Slices or Volume, and the three slice positions.
- **Look:** **Visible** shows or hides the whole box. **Outline** hides only its outline and gizmo,
  so the slices or volume stay in view. The swatch sets the outline colour.

Every edit can be undone. Boxes over 256³ voxels are previewed at a coarser voxel size, but they
are always exported at full resolution.

**Transfer Function** (right): applies to the coloured variable and is shared by all boxes. It
covers:

- a colour preset (Cool to Warm, Viridis, Plasma, Jet, Grayscale);
- the range, automatic from the computed boxes or typed, with an optional log scale;
- an opacity curve drawn over a histogram of the values. Click to add a point, drag to move one,
  right-click or Delete to remove it;
- an **opacity scale** for how quickly the volume becomes opaque.

| Denser volume (opacity scale ×10) | A moved box: stale, preview kept until Compute |
|:---:|:---:|
| ![A denser volume rendering](docs/images/volume_dense.png) | ![A moved box whose old preview stays faded](docs/images/stale.png) |

**Compute** runs on a worker thread with a progress bar and **Cancel**. Opening files and
exporting do too, so the window stays responsive on large grids.

---

## The exported VTI file

One file per box. The name comes from a pattern, by default `{box}_{data}_{run}.vti`. It is
written as VTK XML ImageData with **cell data**, appended raw binary and UInt64 headers:

| Part | Contents |
|---|---|
| `Origin`, `Spacing` | the box's minimum corner and its voxel size `h h h` |
| `Direction` | the box's rotation as a 3 × 3 matrix (written only for rotated boxes) |
| one array per variable | Float32 by default, Float64 if chosen. `NaN` where `mask = 0` |
| `velocity` | a 3-component vector from `u`, `v`, `w` (when the datafile has them) |
| `mask` | Int8: `0` no value, `1` binned, `2` filled |

ParaView opens these directly. Use a *Threshold* on `mask ≥ 1` to drop the empty voxels. The byte
layout follows [`docs/vti_writer.f90`](docs/vti_writer.f90), which the C++ writer was ported
from. Tests compare its output byte for byte against files written by the Fortran original. The
figure script [`tools/readme_figures.py`](tools/readme_figures.py) shows how to read the files
with numpy alone.

---

## Sessions

**File › Save Session** writes an `.evti` file (JSON). It records:

- the grid and datafile;
- the run and coloured variable;
- every box and the selected box;
- the transfer functions;
- the export settings and zone styles;
- the camera.

**Open Session** reads the files again and restores all of it. Boxes come back stale, so press
Compute to see them. The window title shows unsaved changes, and you're asked before anything is
discarded. **File › Open Recent** lists the last eight sessions.

- File paths are saved both relative to the session and absolute, so a case folder can be moved
  or copied together with its session. If a file is missing, you're asked to find it.
- Variables are saved by name, so a session also works with a datafile that lists them in a
  different order.
- **Import Boxes** adds another session's boxes, for example to reuse the same boxes on another
  run of the same geometry.

---

## Preferences

**Preferences…** is in the application menu on macOS (Cmd+,) and in Edit on Linux (Ctrl+,). Its
look and defaults match L3Dv2's Colours tab. **Theme** picks a background (Gray, the default; Dark;
Sky; Paper). **Background gradient** runs it top to bottom, left to right, along a diagonal or out
from a corner; for a plain background give both colours the same value. **Under the cursor** and
**Selected** colour the box outlines (cyan and yellow by default). Apply or OK shows the change;
Reset goes back to the defaults. On dark backgrounds the legend and axis labels switch to light
text.

| Preferences | Dark gradient background |
|:---:|:---:|
| ![The preferences dialog](docs/images/preferences.png) | ![A volume rendering on a dark gradient](docs/images/dark_background.png) |

---

## Keyboard and mouse

Ctrl means Cmd on macOS.

| Mouse | |
|---|---|
| Right-drag / middle-drag / wheel | rotate (about the surface or slice under the cursor) / pan / zoom |
| Left-drag a gizmo arrow | move along a world axis |
| Left-drag a gizmo ring | rotate about a world axis (1° steps; Shift: 15°) |
| Left-drag a face handle | resize by whole voxels, the opposite face staying put |
| Double-click a box | select it (on empty space: deselect) |
| Esc during a drag | cancel the drag |

| Keys | |
|---|---|
| Ctrl+F | Fit All |
| Ctrl+A | Align to Closest Axis (turn the view to the nearest world axis) |
| Ctrl+0 | Reset View (isometric) |
| P / O | Perspective on/off · Box outlines (and gizmo) on/off |
| Ctrl+O / Ctrl+S / Shift+Ctrl+S | Open / Save / Save Session As |
| Shift+Ctrl+G / Shift+Ctrl+O | Open Grid / Open Datafile |
| Ctrl+B · Delete | New Box · Delete Box |
| Ctrl+R / Shift+Ctrl+R | Compute stale boxes / Compute the selected box |
| Ctrl+E | Export VTI |
| Ctrl+Z / Shift+Ctrl+Z | Undo / Redo (a whole drag is one step) |

---

## Tests

```sh
ctest --test-dir build                 # everything
ctest --test-dir build -LE gui         # everything except the GUI self-test
```

| Test | What it checks |
|---|---|
| `vti_writer` | byte-for-byte against the Fortran writer's output, all four value types |
| `vti_readback` | VTK's own reader on rotated, multi-array output with NaNs |
| `us3d_io` | a hand-made two-cube grid: zones, cell sides, triangles, `/xce`, datafile reads |
| `us3d_example` | the example grid: counts, centroids against `conn.h5`, ghost-cell layout |
| `core` | binning, the outside test, the fill and a synthetic extraction, all with exact answers |
| `extract_example` | the example case end to end, from box to exported file |
| `session` | `.evti` round trip, moved folders, defaults, bad files |
| `gui_selftest` | drives the real window: open, box, compute, slices, volume, undo, export, view shortcuts, save and reopen a session |

The example tests need the case in `example/` (`grid.h5`, `conn.h5`, `data.h5`), which isn't
part of the sources. They are skipped when it's missing. The GUI self-test opens a window, so it
needs a desktop session. It saves its screenshots in `build/gui_selftest/`, and most of the
pictures in this README come from it. You can also run it by hand:

```sh
build/extract_vti_gui.app/Contents/MacOS/extract_vti_gui --selftest example/grid.h5 example/data.h5 /tmp/shots
```

---

## Project layout

```
src/
  vti/        VTI writer (C++ port of docs/vti_writer.f90)
  us3d/       grid.h5 and data.h5 readers (HDF5)
  core/       boxes, binning, outside test, fill, extraction: plain C++, no Qt/VTK/HDF5
  extract/    one box + a datafile -> a .vti file
  app/        session state, undo, background jobs, colour maps, .evti files (Qt Core)
  gui/        main window, viewport, panels, dialogs, gizmo, preferences, self-test (Qt + VTK)
tests/        one test_<name>.cpp per test, plus golden files in tests/data
tools/        golden-file generator (gfortran) and the README figure script
docs/         spec, ADRs, TODO, the original Fortran writer, README images
resources/    toolbar icons
```

---

## Design documents

- [`CONTEXT.md`](CONTEXT.md): the glossary (grid file, datafile, run, voxel, binning, fill, mask,
  stale, …).
- [`docs/spec.md`](docs/spec.md): the workflow, algorithm, file layout, main window and shortcuts.
- [`docs/adr/`](docs/adr): one decision record per design choice, for example
  [mask solid voxels](docs/adr/0003-solid-voxels-are-masked.md),
  [rotated boxes via Direction](docs/adr/0006-rotated-boxes-via-direction.md),
  [an explicit Compute button](docs/adr/0008-explicit-compute-button.md) and
  [sessions and undo](docs/adr/0011-sessions-undo-test-driver.md).
- [`docs/TODO.md`](docs/TODO.md): deferred work.

---

## Limitations and plans

- **Voxels outside the domain stay empty** (`mask = 0`). Extrapolating past far-field or symmetry
  boundaries is planned, along with mirroring across symmetry planes.
- **Binning is unweighted.** On grids clustered at walls, many small cells dominate the voxels
  they share. Volume-weighted binning and exact volume centroids are planned. Suggest uses the
  box's mean cell density, so around the example sphere most voxels end up filled rather than
  binned. A larger voxel size bins more of them, at the cost of detail.
- **One solution at a time.** Exporting a series (several runs or datafiles, with a `.pvd`
  collection) is planned.
- **No derived quantities yet** (pressure, Mach, vorticity, …) and no Python scripting.

See [`docs/TODO.md`](docs/TODO.md) for the full list.
