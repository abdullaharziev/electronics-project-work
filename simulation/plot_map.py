"""Draws the simulated street noise map. Run after map_sim:  python3 plot_map.py"""
import csv, os
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

def load(name):
    with open(os.path.join("results", name)) as f:
        return list(csv.DictReader(f))

nodes = load("map_nodes.csv")
truth = load("map_truth.csv")
W, H = 161, 61
T = np.array([float(r["true_dba"]) for r in truth]).reshape(H, W)     # rows = y, cols = x

nx = np.array([float(r["x"]) for r in nodes]); ny = np.array([float(r["y"]) for r in nodes])
est = np.array([float(r["est_dba"]) for r in nodes]); st = [r["status"] for r in nodes]
valid = np.array([s == "OK" for s in st])

# Inverse-distance-weighted map from VALID nodes only (power 2)
gx, gy = np.meshgrid(np.arange(W), np.arange(H))
M = np.zeros((H, W)); wsum = np.zeros((H, W))
for x, y, e in zip(nx[valid], ny[valid], est[valid]):
    w = 1.0 / np.maximum((gx - x) ** 2 + (gy - y) ** 2, 1.0)
    M += w * e; wsum += w
M /= wsum
err = M - T
summary = (f"Map built from {valid.sum()} valid nodes ({(~valid).sum()} flagged too loud, excluded)\n"
           f"Map vs true field over the whole 160 x 60 m area: mean {err.mean():+.2f} dB, "
           f"RMSE {np.sqrt((err**2).mean()):.2f} dB, worst underestimate {err.min():.1f} dB at "
           f"(x={np.unravel_index(err.argmin(), err.shape)[1]}, y={np.unravel_index(err.argmin(), err.shape)[0]})\n")
print(summary, end="")
open(os.path.join("results", "map_summary.txt"), "w").write(summary)

vmin, vmax = 45, 85
fig, axs = plt.subplots(2, 1, figsize=(10, 7.6), sharex=True)
for ax, data, title in [(axs[0], M, "Map built from the nodes' readings (valid nodes only)"),
                        (axs[1], T, "True sound field in the simulation (for comparison)")]:
    im = ax.imshow(data, origin="lower", extent=(0, 160, 0, 60), cmap="YlOrRd", vmin=vmin, vmax=vmax, aspect="equal")
    ax.axhspan(26, 34, color="#555555", alpha=.35, lw=0)
    ax.text(3, 29, "road", color="white", fontsize=8, va="center")
    ax.plot(110, 12, "k^", ms=11)
    if ax is axs[1]:
        ax.annotate("construction\n85 dBA at 5 m", (110, 12), (116, 6), fontsize=8)
        ax.plot(35, 44, "ko", ms=8); ax.annotate("cafe terrace", (35, 44), (39, 48), fontsize=8)
    ax.set_title(title, fontsize=11); ax.set_ylabel("y (m)")
axs[1].set_xlabel("x (m)")
ax = axs[0]
ax.text(160, -9, "\u25B2 construction site (85 dBA at 5 m)     \u2716 node too loud to read (>74 dBA)     \u25CB valid node (reading in dBA)", ha="right", fontsize=8, clip_on=False)
for x, y, e, v in zip(nx, ny, est, valid):
    if v:
        ax.plot(x, y, "o", ms=6, mfc="white", mec="k"); ax.text(x, y + 2.6, f"{e:.0f}", ha="center", fontsize=8)
    else:
        ax.plot(x, y, "X", ms=10, mfc="#7f0000", mec="k"); ax.text(x, y + 3.2, ">74", ha="center", fontsize=8, color="#7f0000", weight="bold")
for x, y in zip(nx, ny): axs[1].plot(x, y, "o", ms=3, mfc="white", mec="k")
cb = fig.colorbar(im, ax=axs, shrink=.8, pad=.02); cb.set_label("dBA")
fig.suptitle("Simulated daytime noise map of a residential street (20 virtual MAX9814 nodes)", fontsize=12)
fig.savefig(os.path.join("..", "docs", "fig4_street_map.png"), dpi=140, bbox_inches="tight")
print("saved docs/fig4_street_map.png")
