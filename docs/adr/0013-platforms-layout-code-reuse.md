# 0013. macOS first; code copied from the sibling apps; solver_set_bcs layout

Date: 2026-12-12. Status: accepted.

## Decision (user, 2026-12-12)
- **Platforms:** macOS first (Homebrew Qt 6, VTK 9.7, HDF5 under `/opt/homebrew`). CMake stays
  platform-neutral (no hardcoded paths, toolchain flags guarded) so Windows/MSYS2 and Linux build,
  but they are not tested in v1.
- **Stack:** C++20, Qt >= 6.7 widgets, VTK 9 (`QVTKOpenGLNativeWidget`, plus `RenderingVolume`,
  `RenderingVolumeOpenGL2`, `IOXML` for tests), HDF5 C library, CMake >= 3.28.
- **Code reuse by copying, not a shared library.** From ICBM_gui (`Coding/agentic_ai_testing/ICBM_gui`):
  `transform_gizmo`, `interactor_style` (trackball rotation, trackpad-jitter fix), `quaternion`,
  `box_geometry`, `command_stack`, `test_driver`, `action_icons`. From solver_set_bcs: the HDF5 `Id`
  wrapper and zone-table reading in `us3d_io`. Each copied file starts with a comment naming its source.
- **Layout:**
  ```
  src/core/   box model, binning, fill, outside test (no Qt, no VTK)
  src/us3d/   grid.h5 / data.h5 readers (HDF5)
  src/vti/    VTI writer (ADR 0001)
  src/gui/    main window, viewport, gizmo, editors (Qt + VTK)
  tests/      test_<name>.cpp, plain asserts, run by ctest
  docs/       ADRs, TODO, vti_writer.f90 (after the port)
  ```
- **Tests:** one executable per module. The writer test checks the layout from the Fortran spec and
  reads the file back with `vtkXMLImageDataReader` (Direction, multi-array, Int8 mask). The binning
  test builds a tiny `grid.h5` / `data.h5` and checks binned, filled and outside voxels.
- **Name:** executable `extract_vti_gui`, window title "Extract VTI".
