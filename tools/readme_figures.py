#!/usr/bin/env python3
"""Figures for README.md (matplotlib + numpy only).

    python3 tools/readme_figures.py <exported.vti> <out_dir>

algorithm.png  the extraction steps on a 2-D toy case: centroids, binning, fill, mask.
export.png     a slice through a real exported VTI image (T and mask), read with numpy:
               the file format needs no VTK to read.
"""
import re
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import ListedColormap
from matplotlib.patches import Circle

CMAP = "coolwarm"


# ---------------------------------------------------------------------------------------------
# A VTI image as written by extract_vti: appended raw data, UInt64 block headers (ADR 0001).

def read_vti(path):
    raw = Path(path).read_bytes()
    start = raw.index(b'<AppendedData encoding="raw">')
    xml = raw[:start].decode()
    data = raw[raw.index(b"_", start) + 1:]
    extent = [int(v) for v in re.search(r'WholeExtent="([^"]+)"', xml).group(1).split()]
    dims = (extent[1] - extent[0], extent[3] - extent[2], extent[5] - extent[4])  # cells
    types = {"Float32": "<f4", "Float64": "<f8", "Int8": "<i1", "Int32": "<i4", "Int64": "<i8"}
    arrays = {}
    for m in re.finditer(r"<DataArray ([^>]*)>", xml):
        attrs = dict(re.findall(r'(\w+)="([^"]*)"', m.group(1)))
        offset = int(attrs["offset"])
        nbytes = int(np.frombuffer(data, "<u8", 1, offset)[0])
        values = np.frombuffer(data, types[attrs["type"]], nbytes // np.dtype(types[attrs["type"]]).itemsize, offset + 8)
        comps = int(attrs.get("NumberOfComponents", 1))
        # i fastest: reshape to (k, j, i[, c])
        shape = (dims[2], dims[1], dims[0]) + ((comps,) if comps > 1 else ())
        arrays[attrs["Name"]] = values.reshape(shape)
    return dims, arrays


def export_figure(vti, out):
    dims, a = read_vti(vti)
    k = dims[2] // 2
    t = a["T"][k].astype(float)
    mask = a["mask"][k]
    t[mask == 0] = np.nan
    fig, axes = plt.subplots(1, 2, figsize=(9.2, 4.2), constrained_layout=True)
    im = axes[0].imshow(t, origin="lower", cmap=CMAP)
    axes[0].set_title("T, middle k-slice (no value: blank)")
    fig.colorbar(im, ax=axes[0], shrink=0.85, label="T")
    colors = ListedColormap(["#3b3b3b", "#4c9be8", "#f2b134"])
    axes[1].imshow(mask, origin="lower", cmap=colors, vmin=-0.5, vmax=2.5)
    axes[1].set_title("mask")
    handles = [plt.Rectangle((0, 0), 1, 1, color=colors(i)) for i in range(3)]
    axes[1].legend(handles, ["0 no value (inside the body)", "1 binned", "2 filled"],
                   loc="upper center", bbox_to_anchor=(0.5, -0.13), ncol=3, fontsize=8, frameon=False)
    for ax in axes:
        ax.set_xlabel("i")
        ax.set_ylabel("j")
    fig.suptitle(f"{Path(vti).name}: {dims[0]} x {dims[1]} x {dims[2]} voxels, arrays: {', '.join(a)}", fontsize=10)
    fig.savefig(out, dpi=150)
    plt.close(fig)


# ---------------------------------------------------------------------------------------------
# The algorithm in 2-D: flow past a cylinder (radius 1) on a grid clustered at the wall.

def toy_case():
    r = 1.0 + 0.012 * (1.32 ** np.arange(16) - 1.0) / 0.32  # cells crowd at the wall
    rc = 0.5 * (r[:-1] + r[1:])
    th = np.linspace(0, 2 * np.pi, 97)[:-1] + np.pi / 96
    R, TH = np.meshgrid(rc, th)
    x, y = R * np.cos(TH), R * np.sin(TH)
    # Potential flow speed past a cylinder.
    u = 1 - np.cos(2 * TH) / R**2
    v = -np.sin(2 * TH) / R**2
    return x.ravel(), y.ravel(), np.hypot(u, v).ravel()


def bin_and_fill(x, y, f, lo, h, n):
    i = np.floor((x - lo) / h).astype(int)
    j = np.floor((y - lo) / h).astype(int)
    inside = (i >= 0) & (i < n) & (j >= 0) & (j < n)
    total = np.zeros((n, n))
    count = np.zeros((n, n))
    np.add.at(total, (j[inside], i[inside]), f[inside])
    np.add.at(count, (j[inside], i[inside]), 1)
    binned = np.where(count > 0, total / np.maximum(count, 1), np.nan)
    centres = lo + h * (np.arange(n) + 0.5)
    cx, cy = np.meshgrid(centres, centres)
    solid = (np.hypot(cx, cy) < 1.0) & (count == 0)  # empty and outside the fluid: masked
    state = np.where(count > 0, 1, 0)
    state[solid] = -1
    filled = binned.copy()
    # Layered fill: each pass averages neighbours that had a value before the pass.
    while True:
        have = ~np.isnan(filled)
        todo = (state == 0) & ~have
        if not todo.any():
            break
        new = filled.copy()
        changed = False
        for jj, ii in zip(*np.nonzero(todo)):
            js, is_ = slice(max(jj - 1, 0), jj + 2), slice(max(ii - 1, 0), ii + 2)
            nb = filled[js, is_][have[js, is_]]
            if nb.size:
                new[jj, ii] = nb.mean()
                changed = True
        filled = new
        if not changed:
            break
    state[(state == 0) & ~np.isnan(filled)] = 2
    return binned, filled, state


def algorithm_figure(out):
    x, y, f = toy_case()
    lo, n = -1.8, 12
    h = 2 * -lo / n
    binned, filled, state = bin_and_fill(x, y, f, lo, h, n)
    vmin, vmax = np.nanmin(filled), np.nanmax(filled)
    extent = (lo, -lo, lo, -lo)
    fig, axes = plt.subplots(1, 3, figsize=(12, 4.3), constrained_layout=True)
    titles = ["1. Centroids and the box's voxels", "2. Binning: mean of the centroids per voxel",
              "3. Fill empty voxels, mask the solid"]
    for ax, title in zip(axes, titles):
        ax.set_title(title, fontsize=11)
        ax.set_xlim(lo - 0.05, -lo + 0.05)
        ax.set_ylim(lo - 0.05, -lo + 0.05)
        ax.set_aspect("equal")
        ax.set_xticks([])
        ax.set_yticks([])
        for g in np.linspace(lo, -lo, n + 1):
            ax.axvline(g, color="0.75", lw=0.6, zorder=3)
            ax.axhline(g, color="0.75", lw=0.6, zorder=3)
    axes[0].scatter(x, y, c=f, s=3, cmap=CMAP, vmin=vmin, vmax=vmax, zorder=4)
    axes[0].add_patch(Circle((0, 0), 1, fc="0.55", ec="0.2", zorder=2))
    axes[0].text(0, 0, "body", ha="center", va="center", color="w", fontsize=10, zorder=5)
    axes[1].imshow(binned, origin="lower", extent=extent, cmap=CMAP, vmin=vmin, vmax=vmax, zorder=1)
    axes[1].add_patch(Circle((0, 0), 1, fill=False, ec="0.2", lw=1, zorder=4))
    axes[1].text(0, 0, "empty\nvoxels", ha="center", va="center", fontsize=9, color="0.3", zorder=5)
    axes[2].imshow(filled, origin="lower", extent=extent, cmap=CMAP, vmin=vmin, vmax=vmax, zorder=1)
    solid = np.ma.masked_where(state != -1, np.ones_like(filled))
    axes[2].imshow(solid, origin="lower", extent=extent, cmap=ListedColormap(["#3b3b3b"]), zorder=2)
    for jj, ii in zip(*np.nonzero(state == 2)):
        cx, cy = lo + h * (ii + 0.5), lo + h * (jj + 0.5)
        axes[2].plot(cx, cy, "o", ms=3.5, mfc="w", mec="k", mew=0.6, zorder=5)
    axes[2].add_patch(Circle((0, 0), 1, fill=False, ec="w", lw=1, ls="--", zorder=4))
    axes[2].text(0, -1.62, "○ filled from neighbours    ■ no value (mask 0)", ha="center", fontsize=8.5,
                 bbox=dict(fc="w", ec="none", alpha=0.85), zorder=6)
    fig.savefig(out, dpi=150)
    plt.close(fig)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    algorithm_figure(out / "algorithm.png")
    export_figure(sys.argv[1], out / "export.png")
    print("wrote", out / "algorithm.png", out / "export.png")
