# 0008. Previews are recomputed only by an explicit Compute button

Date: 2026-12-12. Status: accepted.

## Context
Binning is one pass over every centroid; on large grids that takes seconds. Options were to
recompute automatically when a gizmo drag ends or a field is edited, or only on request.

## Decision (user, 2026-12-12)
Nothing is recomputed automatically. A **Compute** action recomputes the previews.

Details (proposed with the decision; change if they don't fit):
- Any change that invalidates a box's preview marks it **stale**: moving, rotating, resizing,
  a new voxel size, or a new datafile, run or variable selection. Stale boxes are flagged in the
  box list, and the viewport keeps their last preview visible but greyed or labelled.
- **Compute** recomputes every stale box (Compute Selected does only the selected box). It runs on
  a worker thread with a progress bar and can be cancelled; the UI stays live.
- While dragging the gizmo only the box outline moves.
- Boxes over the voxel budget (ADR 0007) preview at a coarser voxel size (shown as "preview at 2h").
- **Export** always bins at the true voxel size, computing whatever it needs itself.

## Consequences
- No surprise multi-second stalls while editing boxes; the user decides when to pay for a pass.
- One Compute after several edits does one pass over the centroids for all stale boxes together.
