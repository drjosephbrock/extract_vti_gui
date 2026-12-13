# 0007. Each box has one isotropic voxel size, and spans whole voxels

Date: 2026-12-12. Status: accepted.

## Decision (user, 2026-12-12)
- A box's resolution is one **voxel size** h (cubic voxels, always). Not voxel counts, and no
  anisotropic option.
- The box's extent is always a whole number of voxels along each of its axes. Dragging a face
  moves it in steps of h; changing h rounds each extent **up** so the box still covers what was drawn.
- Shown read-only beside h: nx x ny x nz, total voxels, estimated file size
  (voxels x selected variables x 4 or 8 bytes, + 3 more arrays' worth for `velocity`, + 1 byte for `mask`).
- **Suggest:** h = (V_box / n)^(1/3), n = number of centroids in the box, rounded to two significant
  digits, so most voxels are binned rather than filled.
- **Size guard:** warn above a voxel budget (default 256^3, about 16.8 M voxels); refuse only when
  the image would not fit in memory.

## Consequences
- The voxel size can't follow anisotropic grid stretching (thin boundary layers): a box sized for
  the wall-normal spacing is very fine in the other directions. Rotating the box doesn't help.
