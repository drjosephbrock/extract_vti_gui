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
- **Remote server, `extract_server`** (idea, 2026-12-15), like ParaView's pvserver: the heavy work
  runs on the HPC system and the GUI stays local.
  - *Why it fits:* the compute stack (`evti_us3d`, `evti_core`, `evti_extract`, `evti_vti`) needs
    only C++20 and HDF5, no Qt or VTK, so a headless server builds with the HDF5 module. Reading,
    the outside test, binning and VTI export stay on the cluster; exported files land on its
    filesystem.
  - *What crosses the wire:* zone list, runs, variables; boundary triangles (decimated for display
    on big grids); box previews of the coloured variable (8-bit or capped resolution: 256³ floats
    is 64 MB); histograms, progress, voxel counts for Suggest. The GUI sends box shapes, Compute,
    Export, Cancel. Rendering stays local (no remote rendering needed: previews are already
    reduced data).
  - *Connection:* (1) default: the GUI runs `ssh <host> [srun …] extract_server --stdio` and talks
    over the pipe (SSH auth, no open ports); (2) pvserver style: `extract_server --port N` in a
    batch job, `ssh -L` tunnel, a reverse-connect option for nodes that refuse inbound
    connections, bound to localhost with a one-time token.
  - *Steps:* (a) a backend interface between the GUI and the data, with today's in-process code
    as the local backend; the GUI now reads `Project::grid()` / `datafile()` directly in ~15
    places (`main_window.cpp`, `box_panel.cpp`, `dialogs.cpp`: boundary, zones, centroids for
    Suggest and New Box, runs and variables, paths); (b) the server and a remote backend
    (JSON header + binary payload messages, progress, Cancel); (c) a Connect dialog and a remote
    file browser; sessions record the server, paths are server paths; (d) a loopback-server
    run of the GUI self-test.
  - *Limits:* one node's threads, no MPI (100M cells: a few GB of centroids plus ~0.8 GB per
    variable); a dropped connection loses the server's loaded state (the session keeps the boxes).
  - *Open questions:* the cluster's scheduler (Slurm?) and whether compute nodes accept inbound
    connections from the login node. Start with an ADR (protocol, connection modes, preview size
    limits).
