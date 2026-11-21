"""Plots the CSV files written by test_host. Run: python3 plot_results.py"""
import csv, os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

def load(name):
    with open(os.path.join("results", name)) as f:
        return list(csv.DictReader(f))

out = os.path.join("..", "docs")
os.makedirs(out, exist_ok=True)
tr = load("transfer.csv")
gains = sorted({float(r["gain_db"]) for r in tr})
col = {40.0: "#1f77b4", 50.0: "#d62728", 60.0: "#2ca02c"}

# Figure 1: transfer curves (what the ADC sees)
fig, ax = plt.subplots(figsize=(7, 4.2))
for g in gains:
    rows = [r for r in tr if float(r["gain_db"]) == g]
    ax.plot([float(r["spl"]) for r in rows], [float(r["meas_db"]) for r in rows],
            color=col[g], label=f"{g:.0f} dB gain")
ax.set_xlabel("True sound level, 1 kHz tone (dB SPL)")
ax.set_ylabel("Measured level (dB re 1 ADC count, A-weighted)")
ax.set_title("MAX9814 response: linear, then AGC plateau, then clipping")
ax.grid(alpha=.3); ax.legend()
fig.tight_layout(); fig.savefig(os.path.join(out, "fig1_transfer.png"), dpi=140); plt.close(fig)

# Figure 2: estimation error
fig, axs = plt.subplots(1, 2, figsize=(11, 4.2), sharey=True)
for g in gains:
    rows = [r for r in tr if float(r["gain_db"]) == g]
    axs[0].plot([float(r["spl"]) for r in rows], [float(r["err_1pt"]) for r in rows],
                color=col[g], label=f"{g:.0f} dB gain")
axs[0].set_title("One-point calibration at 70 dB")
rows = [r for r in tr if float(r["gain_db"]) == 50.0]
axs[1].plot([float(r["spl"]) for r in rows], [float(r["err_1pt"]) for r in rows],
            color="#999999", ls="--", label="one-point")
axs[1].plot([float(r["spl"]) for r in rows], [float(r["err_lut"]) for r in rows],
            color=col[50.0], label="calibration table")
axs[1].set_title("50 dB gain: one-point vs calibration table")
for a in axs:
    a.axhline(0, color="k", lw=.6); a.axhspan(-1, 1, color="green", alpha=.08)
    a.set_xlabel("True sound level (dB SPL)"); a.grid(alpha=.3); a.legend(); a.set_ylim(-35, 20)
axs[0].set_ylabel("Estimate minus true level (dB)")
fig.tight_layout(); fig.savefig(os.path.join(out, "fig2_error.png"), dpi=140); plt.close(fig)

# Figure 3: step response
st = load("step.csv")
t = [float(r["t"]) for r in st]
fig, ax = plt.subplots(figsize=(7, 4.2))
ax.plot(t, [float(r["true_dba"]) for r in st], "k--", label="true level")
ax.plot(t, [float(r["est_dba"]) for r in st], color=col[50.0], label="estimate")
ax.set_xlabel("Time (s)"); ax.set_ylabel("dBA")
ax.set_title("AGC release: readings stay low for ~3 s after a loud event")
ax.grid(alpha=.3); ax.legend()
fig.tight_layout(); fig.savefig(os.path.join(out, "fig3_step.png"), dpi=140); plt.close(fig)
print("figures written to", os.path.abspath(out))
