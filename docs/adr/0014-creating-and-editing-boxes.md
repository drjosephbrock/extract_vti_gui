# 0014. Creating and editing boxes

Date: 2026-12-12. Status: accepted.

## Decision (user, 2026-12-12)
- **New Box** (toolbar + menu), three ways: around the **selected boundary zones** (picked in the
  viewport or the zone list), around **everything visible**, or from a typed **centre, size and
  rotation**. Around-zone boxes get a margin of 10 % of the zones' largest extent. The voxel size
  starts at Suggest (ADR 0007). Names: "Box 1", "Box 2", ...
- **Box editor:** a live, non-modal panel like ICBM_gui's. Box list (with the stale flag) on the
  left; the selected box's name, centre, size, rotation (Euler degrees shown, quaternion stored),
  voxel size with nx x ny x nz and file size, display mode, colour, visible on the right.
  Duplicate ("<name> copy") and Delete. Every committed field is one undoable command, so the
  editor, gizmo and undo stay in step. Selecting a row selects the box and puts the gizmo on it.
- **Gizmo** (ICBM_gui's `TransformGizmo`): double-click a box or select it in the editor. Arrows
  move along world axes, rings rotate about them (1°, Shift 15°), face handles move one face along
  its normal in the box's frame in whole voxels (ADR 0007). A box is never thinner than one voxel.
  A whole drag is one undo step; Esc cancels a drag, Esc again puts the gizmo away.
