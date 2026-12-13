# 0005. One VTI image per box, holding every selected variable

Date: 2026-12-12. Status: accepted.

## Decision (user, 2026-12-12)
- **One VTI image per extraction box.** Each selected variable is its own `<CellData>` array, plus
  `mask` (ADR 0003). This extends the `vti_writer.f90` spec (one scalar per file): the appended
  section holds one block per array, `[UInt64 byte count][data]`, back to back, and each
  `<DataArray>`'s `offset` is the byte position of its block after the `_`.
- **Variables:** a checklist of the datafile's `svnames` in the export panel, all ticked by default.
- **Velocity:** when the datafile has u, v and w, they are also written as one 3-component
  `velocity` array (interleaved per voxel), so ParaView glyphs and stream tracers work directly.
- **Precision:** Float32 by default, Float64 optional. `mask` is always Int8.
- **Derived quantities** (density, pressure, Mach, |u|, vorticity, ...): not in v1; see `docs/TODO.md`.

## Consequences
- The writer needs multi-array and multi-component support (`NumberOfComponents="3"`) and
  Int8 (`type="Int8"`) beyond the four types in the Fortran spec.
- The velocity components are written twice (as scalars and as the vector) when all are ticked.
