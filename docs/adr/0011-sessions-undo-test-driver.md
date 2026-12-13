# 0011. Session files, undo/redo and a scripted GUI test driver; no Python in v1

Date: 2026-12-12. Status: accepted.

## Decision (user, 2026-12-12)
- **Session file** `.evti` (JSON): grid file and datafile paths, the current run; the boxes
  (name, centre, orientation quaternion, extent in voxels, voxel size, display mode, colour,
  visibility, slice positions); the variable selection; transfer functions; export settings;
  camera. Opening one re-reads the files and marks every box stale (ADR 0008). **Import Boxes**
  copies the boxes from another session: the same boxes on another run of the same geometry.
- **Undo/redo** for box edits and box selection, on a command stack copied from ICBM_gui
  (`src/commands/command_stack.h`). One gizmo drag = one undo step; Esc cancels a drag in progress.
  Compute, Export and opening files are not undoable.
- **Scripted GUI test driver** copied from ICBM_gui (`src/gui/test_driver.h`): an env var names a
  script of `open`, `action`, `click`/`drag`, `expect`, `snap`, `quit`; mouse events go straight to
  the viewport as Qt events.
- **Python console / scripting:** not in v1, see `docs/TODO.md`.

## Implementation notes (2026-12-12)
- **Undo uses Qt's `QUndoStack`, not ICBM_gui's command stack.** It does what's needed (push, undo/redo
  actions with their text, clean state) with nothing to copy. Each `Project::addBox`, `editBox` and
  `deleteBox` is one command. A drag (gizmo or slice slider) updates the box live through
  `previewEdit` and pushes a single command at release (`finishLiveEdit`, from the box as it was
  at the press). Box *selection* isn't undoable yet: selecting a box is cheap to redo by hand,
  and stacking selections in history mostly gets in the way.
- **Test driver, first step:** `extract_vti_gui --selftest grid.h5 data.h5 out_dir` (ctest
  `gui_selftest`, label `gui`) drives the real window through open, new box, rotate, compute,
  slices, volume, undo, a stale move and export, and saves screenshots. It calls the window's
  methods directly rather than replaying mouse events; the ICBM-style scripted driver is still
  to come with sessions.

## Sessions as built (2026-12-13)
- `.evti` is indented JSON (`"format": "extract_vti session", "version": 1`). Files are stored
  both relative to the session and absolute. Loading prefers the relative path when it exists, so
  a case folder can be moved or copied with its session. A missing grid or datafile is offered to
  the user to find; without a datafile the grid and boxes still load.
- Variables (coloured, export list) and transfer functions are stored **by name**, not index: a
  session applies to another datafile whose variables come in a different order.
- Box orientations are written with full precision and read back bit for bit (re-normalised
  only if a hand edit left them off unit length). A reopened box is then exactly the same
  geometry (ADR 0008).
- Opening a session reads the grid, then the datafile, then restores boxes (new ids, no
  previews: all stale), zone styles, transfer functions, run, export settings and camera. The undo
  history starts empty. The window title shows the session and an edited marker; closing,
  opening another session or a new grid asks to save. File > Open Recent keeps 8.
- **Import Boxes** adds another session's boxes as one undo step.
- Viewport background and the outline toggle are user preferences (QSettings), not session state.
