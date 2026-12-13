# 0010. Export writes the current datafile and run, one VTI per box

Date: 2026-12-12. Status: accepted.

## Decision (user, 2026-12-12)
- **Export dialog:** output folder; file name pattern, default `{box}_{data}_{run}.vti`
  (`{box}` box name, `{data}` datafile name without extension, `{run}` run name, e.g. `run_1`);
  a checklist of boxes, default every visible box; precision (ADR 0005).
- Exports the **current** datafile and run only (the run is picked beside the datafile in the
  main window when the file has more than one).
- Before reading values, the datafile's `interior` row count must equal the grid's **nc + ng**
  (`/info/grid` attributes): US3D datafiles hold one row per cell followed by one per ghost cell.
  Only rows 0..nc-1 are binned. A mismatch is an error naming both counts. (Amended 2026-12-12
  after `example/`: 483 132 = 451 380 + 31 752.) **Confirmed on the example:** row nc + k is the
  ghost of boundary face k in `/ifn` order. At the no-slip wall the ghost's u is minus its cell's
  to 4e-7, elsewhere equal to 1.6e-4; reading the ghosts as the first rows instead is worse than
  random pairing (`test_us3d_example`).
- Existing files: one confirmation listing those that would be overwritten.
- **Series export** (many datafiles/runs, a `.pvd` collection per box): not in v1, see `docs/TODO.md`.
