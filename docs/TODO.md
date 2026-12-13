# TODO / deferred

- **Extrapolation outside the domain** (deferred 2026-12-12). Outside voxels stay empty (ADR 0003).
  Later: extrapolate voxels past far-field / outflow / symmetry faces (mask 3) while keeping
  solids empty. Tell them apart by the zone of the nearest boundary face (ADR 0004), with a
  per-zone "solid" checkbox defaulting from the BC type.
- **Mirroring across symmetry planes** (idea, 2026-12-12): fill the far side of a symmetry plane
  with the reflected data (vector components flipped) to view a whole body from a half-model.
- **Derived quantities** (deferred 2026-12-12): density (sum of species densities), pressure,
  Mach, |u|, vorticity, ... Pressure and Mach need the datafile's gas model.
- **Series export** (deferred 2026-12-12): pick several datafiles and/or runs; each box writes one
  VTI per solution plus a `{box}.pvd` collection (timestep from the datafile's iteration/time,
  else its order) so ParaView opens it as a time series. Reuse the grid and the centroid-to-voxel
  map; re-read only the variables per solution.
- **Suggest on clustered grids** (seen 2026-12-12): Suggest uses the box's mean cell density.
  Around the example sphere cells crowd near the wall, so the suggested h (0.082) left only 18 %
  of voxels binned and 68 % filled. A median local spacing (e.g. from nearest-centroid distances)
  may suit volume rendering better.
- **Python console / scripting** (deferred 2026-12-12), like ICBM_gui's embedded `icbm` module.
- **Volume-weighted binning** (2026-12-12): weight each centroid by its cell volume so voxels that
  straddle a boundary layer aren't dominated by its many small cells. US3D doesn't store volumes;
  compute them from `/ifn` + `/xcn`. Do it together with **exact volume centroids** (ADR 0015):
  both come from splitting each cell into tetrahedra.
