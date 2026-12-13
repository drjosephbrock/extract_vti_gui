# 0001. The VTI writer is a C++ port of vti_writer.f90

Date: 2026-12-12. Status: accepted.

## Context
The GUI is C++ (Qt + VTK, like ICBM_gui and solver_set_bcs). The user supplied `vti_writer.f90`,
a Fortran module that writes one cell-centred scalar on a uniform box as `.vti`, and asked that
exports use it. Options considered: link the Fortran through a `bind(C)` shim; a separate Fortran
extractor program driven by a job file (ICBM's GUI + engine split); or port the writer to C++.

## Decision
Port it to C++ and treat `vti_writer.f90` as the format spec: `<VTKFile type="ImageData"
version="1.0" header_type="UInt64">`, host byte order, extents in point indices `0 nx 0 ny 0 nz`,
`Origin` = the box's min corner (a point, not a cell centre), `Spacing` = cell size, data under
`<CellData>` in `format="appended"` with `<AppendedData encoding="raw">`, `_` then per block a
UInt64 byte count and the values in i-fastest order. Supported value types Int32, Int64, Float32,
Float64.

When the port is done, move `vti_writer.f90` to `docs/` (kept as the reference spec, not built).
**Done 2026-12-12:** `src/vti/vti_writer.{h,cpp}`; the spec is `docs/vti_writer.f90`.
`tools/make_vti_goldens.sh` compiles the spec's module with gfortran and writes
`tests/data/f90_*.vti`; `test_vti_writer` requires byte-identical output for one scalar of each
type, including the spec's real formatting (`es23.15` fields: two or three spaces between values).
`test_vti_readback` reads the extended output back with `vtkXMLImageDataReader`.

## Consequences
- No Fortran compiler in the build; the toolchain matches the sibling apps.
- The interpolation runs in the GUI process (the preview needs the image in memory anyway).
  There is no headless/cluster extractor unless one is added later.
- Extensions to the format (more arrays per file, orientation) are made in the C++ writer and
  recorded in later ADRs.
