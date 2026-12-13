# 0009. Viewport: boundary surfaces, box outlines, and each box as slices or a volume

Date: 2026-12-12. Status: accepted.

## Decision (user, 2026-12-12)
- **Scene:** the grid's boundary surfaces by zone (show/hide and an opacity slider per zone), box
  outlines (ICBM's yellow hover / red selection), and each computed box's preview.
- **Display mode per box: Slices (default) or Volume.**
  - *Slices:* three planes through the box, normal to its own axes, coloured by the colour map.
    Each plane's position is adjustable along its axis.
  - *Volume:* `vtkSmartVolumeMapper` (honours the image's `Direction`), coloured and made
    transparent by the transfer function.
  - The outline is always drawn.
- **Coloured variable:** one at a time, picked in the toolbar, used by every box.
- **Transfer-function editor** (a docked panel modelled on ParaView's Color Map Editor): a histogram
  of the variable over all computed boxes, a piecewise-linear opacity curve (click adds a point,
  drag moves it, Delete removes it), a colour-map preset, the data range (auto or typed, optional
  log scale), and a global opacity scale (unit distance).
- **One transfer function per variable,** shared by all boxes and remembered when switching.
- Outside voxels (NaN, mask 0) are always fully transparent in volumes and blank in slices.

## Consequences
- Slices use only the colour map; the opacity curve applies only in Volume mode.
