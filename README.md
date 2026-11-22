# Self-Powered Noise Mapper (MAX9814)

A privacy-friendly noise level node built around the **MAX9814** microphone amplifier. It estimates sound level in **dBA**, shows it on three LEDs (quiet / moderate / loud), and keeps no raw audio.

**Status:** a hardware prototype using a KY-037 sound module was built and tested (see below). The improved MAX9814 design is **simulation only**: no MAX9814 has been built or measured. The microphone, amplifier, AGC and ADC are modelled in software from the datasheet, and the same signal-processing code runs on a PC (for validation) and inside a Wokwi Arduino Uno sketch (for the demo). Values that are assumptions, not datasheet numbers, are labelled as such.

## Hardware prototype (KY-037)

Before the MAX9814 design, I built a working prototype on an Arduino Uno with a KY-037 sound module, three LEDs (green, yellow, red) and a 9 V battery. The sketch measures the peak-to-peak ADC value over 50 ms and lights an LED zone.

![Prototype photo](prototype/prototype-overview.jpg)
![Prototype close-up](prototype/prototype-closeup.jpg)
![Wiring diagram](prototype/wiring.png)

| KY-037 pin | Arduino Uno |
|---|---|
| AO (analog out) | A0 |
| + | 5 V |
| G | GND |

| LED | Arduino pin |
|---|---|
| Green (quiet) | D4 |
| Yellow (moderate) | D3 |
| Red (loud) | D2 |

Firmware: `prototype-firmware/soundlvl.ino`.

**What I found:** KY-037 is inaccurate and crude, quet sounds are not registred, distance and direction affect readings too much, same sound can give different readings, and most importantly the module outputs raw ADC counts, not dB, and has no fixed sensitivity, so it cannot give a calibrated dBA value. This is why the project moved to a microphone amplifier with a known gain structure, the MAX9814.

## Key finding

The MAX9814's automatic gain control (AGC) is both the reason it is attractive and the reason it is hard to use for measurement:

- Its gain can only be reduced by **20 dB** (the variable-gain stage runs 20 dB → 0 dB). Beyond that range the output simply rises again until it clips.
- Below the AGC threshold the chip is **linear**, so a calibrated dBA estimate is accurate (within about 0.4 dB in simulation between 36 and 76 dBA).
- Inside the AGC range the output barely changes with input, so tiny errors are **amplified about 10×**. A 1.5 kHz siren at 95 dB SPL read **+8 dB** too high, and a ±1 dB difference in AGC threshold between units gave about ±9 dB error.
- After a loud event the gain recovers slowly, so readings are **too low for about 3 s**.

So the design reports a number only in the linear range (35–74 dBA), flags anything louder as "too loud to measure" (still shown as LOUD), and ignores readings for about 4 s after such an event.

![Transfer curves](docs/fig1_transfer.png)

## How it works

Per reading (`wokwi/sketch.ino`, built from `simulation/max9814_core.h`):

1. The ADC fills a **64-sample buffer** (16 kHz).
2. Each sample has its DC offset removed and goes through the **A-weighting filter** (3 biquads designed for 16 kHz).
3. The squared output is added to a running power sum.
4. The buffer is **wiped immediately** with `secureWipe()`.
5. After 32 blocks (**2048 samples = 128 ms**) the average power in dB (relative to one ADC count) goes through a **calibration table** that converts it to dBA.
6. The status is checked (valid range 35–74 dBA, AGC recovery hold-off), the LED zone is chosen with hysteresis, and only the dBA value is printed.

Raw ADC samples exist only in the 64-sample buffer (128 bytes) and live for a few milliseconds.

## The virtual MAX9814

| Part of the model | Value | Source |
|---|---|---|
| Gain settings (AGC off) | 40 / 50 / 60 dB | datasheet |
| AGC range | 20 dB (VGA 20 → 0 dB) | datasheet |
| AGC threshold | 1.4 Vp-p (VTH = 0.7 V) | datasheet example; the breakout's actual value must be measured |
| Attack time | 1.1 ms (CCT = 470 nF) | datasheet |
| Hold time | 30 ms | datasheet |
| Release time | attack × ratio (1:500 / 1:2000 / 1:4000) | datasheet ratios; the exact definition is a modelling assumption |
| Output | 1.25 V bias, ±1 V swing (2 Vpp) | datasheet |
| Input noise | 30 nV/√Hz | datasheet |
| Compression slope above threshold | 10:1 | **assumed** (not specified) |
| Electret sensitivity | −44 dBV/Pa | **assumed** (typical capsule) |
| Capsule self-noise | 33 dBA | **assumed** |
| ADC | 10-bit, 5 V (Uno), 0.5 LSB noise | Uno spec; noise **assumed** |

The AGC is a simplified behavioural model (peak detector with attack, hold and release, then gain reduction above the threshold). It is not the chip's internal circuit, so real units will differ, especially in the compression slope, which controls how badly the plateau region behaves.

**Chosen configuration:** 50 dB gain (GAIN pin to GND) and A/R 1:2000 (A/R pin to VDD), which gave the best compromise between noise floor and linear range (see below). Check your breakout board's documentation for how its pins are wired.

## Repository contents

```
README.md
prototype/
  prototype-overview.jpg   photo of the built prototype
  prototype-closeup.jpg    close-up
  wiring.png               wiring diagram
prototype-firmware/
  soundlvl.ino             KY-037 prototype sketch
simulation/
  max9814_core.h       MAX9814 model + A-weighting + calibration (master copy)
  test_host.cpp        validation suite, writes results/*.csv
  plot_results.py      makes the figures in docs/
  results/             test output, CSV files, calibration table
wokwi/
  sketch.ino           self-contained Wokwi sketch (generated)
  glue.ino.in          sketch template (scenes, LEDs, printing)
  diagram.json         Wokwi circuit: Uno + 3 LEDs with resistors
tools/
  build_sketch.py      builds wokwi/sketch.ino from the core + table + template
docs/
  fig1_transfer.png, fig2_error.png, fig3_step.png
```
## Prerequisites
The following tools are required to build and run the project simulations:
**C++ compiler:**
 + Windows: Visual Studio 2022 with the Desktop development with C++ workload (MSVC), or MinGW-w64 (GCC).
 + Linux/macOS: GCC or Clang.

**Python 3.10 or newer for running the plotting and sketch-generation scripts.**

**Python libraries:** NumPy and Matplotlib.

**Arduino Uno and KY-037 module:** Required only for reproducing the physical prototype.

**Wokwi:** Optional, for running the virtual Arduino demonstration.

## Installation and setup
**Clone the repository:**
```
git clone ![REPOSITORY_URL](https://github.com/abdullaharziev/electronics-project-work.git)
cd electronics-project-work-main
```
**Install the required Python dependencies:**
```
python -m pip install -r requirements.txt
```
On Linux/macOS, use python3 instead of python if necessary.

**Make sure a C++ compiler is available before running the PC simulations.** Windows users using MSVC should execute the commands from Developer PowerShell for Visual Studio 2022.

## Running it

**In Wokwi:** create an Arduino Uno project, replace its `diagram.json` and `sketch.ino` with the files from `wokwi/`, and press play. No sensor is needed. The Serial Monitor prints one line per reading:

```
t_s,scene,true_dBA,est_dBA,status,zone
1.8,conversation,62.2,62.2,OK,MODERATE
4.4,siren,95.9,>74,HIGH,LOUD
```

The sketch plays five scripted scenes (quiet office, conversation, busy street, siren, quiet again), so you can see the AGC range limit and the recovery hold-off. The Uno simulates this much slower than real time, so expect it to take a while.

**On a PC (validation):**
 + macOS/Linux:
```
cd simulation
mkdir -p results
g++ -O2 -o test_host test_host.cpp -lm
./test_host
python3 plot_results.py
cd .. && python3 tools/build_sketch.py   # regenerates wokwi/sketch.ino
```
 + Windows:
```
cd simulation
mkdir results -ErrorAction SilentlyContinue
cl /O2 /EHsc test_host.cpp
.\test_host.exe
python plot_results.py
cd ..
python tools/build_sketch.py
```
## Results (simulation)

**A-weighting filter** (AGC off, 85 dB SPL tone, calibrated at 1 kHz): error between −0.5 and +0.2 dB from 63 Hz to 4 kHz (−0.49 dB at 4 kHz, the largest).

**Gain setting study** (1 kHz tone, one-point calibration at 70 dB, error in dB):

| True level (dBA) | 40 dB gain | 50 dB gain | 60 dB gain |
|---|---|---|---|
| 30 | +15.2 | +8.6 | +5.7 |
| 40 | +6.8 | +2.1 | +1.1 |
| 50 | +1.4 | +0.3 | +0.1 |
| 60–70 | ≈ 0 | ≈ 0 | ≈ 0 |
| 80 | 0.0 | 0.0 | −7.4 |
| 90 | 0.0 | −7.3 | −16.3 |
| 100 | −7.3 | −16.3 | −23.3 |

| Noise floor (silence reads as) | 40 dB gain | 50 dB gain | 60 dB gain |
|---|---|---|---|
| 10-bit ADC (Uno) | 44.9 dBA | 37.8 dBA | 34.3 dBA |
| 12-bit ADC | 36.7 dBA | 34.1 dBA | 33.7 dBA |

Higher gain lowers the noise floor but brings the AGC in at a lower level. On a 10-bit ADC, 50 dB gain gives a usable range of about 38–82 dBA for tones. A 12-bit ADC with 40 dB gain would cover about 37–92 dBA, a better match for urban noise.

![Error curves](docs/fig2_error.png)

**Calibrated accuracy** (50 dB gain, calibration table, 1 kHz tone at levels between table points): within ±0.4 dB from 36 to 76 dBA, −0.9 dB at 31 dBA (noise floor).

**Signals the calibration never saw** (same table):

| Scene | True dBA | Estimate | Error |
|---|---|---|---|
| 200 Hz tone, 60 dB SPL | 49.2 | 49.1 | −0.1 |
| 200 Hz tone, 80 dB SPL | 69.2 | 69.1 | 0.0 |
| 500 Hz tone, 70 dB SPL | 66.8 | 66.7 | 0.0 |
| 2 kHz tone, 70 dB SPL | 71.2 | 71.2 | 0.0 |
| 4 kHz tone, 70 dB SPL | 71.0 | 70.5 | −0.5 |
| White noise, 60 dB SPL | 58.7 | 58.8 | 0.0 |
| White noise, 75 dB SPL | 73.7 | 73.8 | 0.0 |
| White noise, 90 dB SPL | 88.7 | 76.2 | −12.5 (flagged) |
| Siren 1.5 kHz, 95 dB SPL | 95.9 | 104.0 | +8.1 (flagged) |
| 100 Hz 90 dB + white 52 dB | 70.9 | 63.5 | **−7.4 (not flagged)** |

**Unit-to-unit variation:** a ±2 dB difference in microphone sensitivity shifts every reading by ±2 dB, and a one-point correction at 70 dB removes it. A ±1 dB difference in AGC threshold gives no error below the knee but about ±9 dB error above it, and a one-point correction cannot fix that.

**AGC dynamics:** after a step from 60 dB to 95 dB the worst reading is +2.5 dB high; after the step back down it is **−11.5 dB low**, and readings need about **3.1 s** to return to within 1.5 dB.

![Step response](docs/fig3_step.png)

Simulated street noise map

To test the mapping goal without hardware, simulation/map_sim.cpp places 20 virtual nodes (the same MAX9814 model, 50 dB gain, A/R 1:2000, 10-bit ADC) along an invented 160 m × 60 m residential street during the day. Each node measures its own position's sound, applies the calibration table, and reports one dBA value; the map is then interpolated from those readings.

Sound sources (invented for the demo): traffic 62 dBA at 10 m from the road centre line, a construction site 85 dBA at 5 m, a cafe terrace 60 dBA at 3 m, and 45 dBA ambient. Assumptions: free field (no buildings or reflections), level falling 6 dB per doubling of distance from each point source, traffic modelled as a row of point sources, broadband sound modelled as white noise and the construction site as an 800 Hz tone. Each node's microphone sensitivity is randomly offset (standard deviation 1.5 dB) and not individually calibrated.

## Simulated street noise map
 
To test the mapping goal without hardware, `simulation/map_sim.cpp` places **20 virtual nodes** (the same MAX9814 model, 50 dB gain, A/R 1:2000, 10-bit ADC) along an invented 160 m × 60 m residential street during the day. Each node measures its own position's sound, applies the calibration table, and reports one dBA value; the map is then interpolated from those readings.
 
**Sound sources (invented for the demo):** traffic 62 dBA at 10 m from the road centre line, a construction site 85 dBA at 5 m, a cafe terrace 60 dBA at 3 m, and 45 dBA ambient. Assumptions: free field (no buildings or reflections), level falling 6 dB per doubling of distance from each point source, traffic modelled as a row of point sources, broadband sound modelled as white noise and the construction site as an 800 Hz tone. Each node's microphone sensitivity is randomly offset (standard deviation 1.5 dB) and not individually calibrated.
 
![Simulated street noise map](docs/fig4_street_map.png)
 
| Result | Value |
|---|---|
| Nodes | 20 (19 valid, 1 flagged "too loud", >74 dBA) |
| Error at valid nodes | mean −0.35 dB, RMSE 1.26 dB, worst 2.7 dB |
| Whole-map error (interpolated, valid nodes only) | mean −1.3 dB, RMSE 3.9 dB |
| Worst map error | −24 dB at the construction site |
 
What it shows:
- Node errors follow the random sensitivity offsets, so one-point calibration of each unit would remove most of them.
- The loudest spot has no valid reading: the node 8 m from the construction site is above the usable range, and the map there is too low (−24 dB). The loudest places are exactly where this configuration cannot measure.
- Even a perfect node cannot capture a sharp local peak with 20 sparse nodes; the map smooths it out.
This is a **simulated demonstration**, not real noise data. It shows that the pipeline, privacy design and limitations work together at network level; the sound field itself is invented.
 
Run it with:
 +macOS/Linux
```
cd simulation
g++ -O2 -o map_sim map_sim.cpp -lm
./map_sim > results/map_output.txt
python3 plot_map.py
```
 + Windows:
```
cd simulation
cl /O2 /EHsc map_sim.cpp
.\map_sim.exe > results\map_output.txt
python plot_map.py
```
## Privacy

- Only dBA values are printed or stored. Raw samples exist only in a 64-sample buffer that is wiped after every block.
- The demo prints a value every 128 ms so the LEDs react quickly. **A deployed node should average to at least 1 s (preferably longer) before storing or transmitting.** Level values contain no audio, but a fast series of levels can still reveal speech activity and rhythm, so this project does not claim they are completely free of information.

## Power budget (estimate)

The MAX9814 draws about 3.1 mA typically (6 mA maximum) and has a shutdown pin (about 0.01 µA typical), so it can be switched off between readings. Duty-cycling should also reset the AGC to full gain at each wake-up, which would avoid the slow-recovery problem (not modelled).

The figures below are **calculated from assumed currents, not measured**: 3.3 V supply, 80 % converter efficiency, ESP32-class board assumed at 33.6 mA active plus the MAX9814 (36.7 mA total) for the 1 s reading, 0.1 mA deep sleep with the MAX9814 shut down, Wi-Fi burst of 3 s at 120 mA, one 18650 cell of about 9.25 Wh, and a solar panel yielding 3 peak-sun hours per day at 60 % system efficiency. Microphone warm-up time after power-up is not modelled.

| Scenario | Average current | Energy per day | One 18650 lasts | Solar |
|---|---|---|---|---|
| A: 1 s reading every 10 s, transmit 3 s every 5 min | 5.0 mA | 0.49 Wh | about 19 days | 0.5 W panel (about 0.9 Wh/day) |
| B: 1 s reading every 60 s, transmit 3 s every 15 min | 1.1 mA | 0.11 Wh | about 84 days | well under 0.5 W |

## Limitations

- Everything here is **simulated**. The assumed values (compression slope, electret sensitivity, capsule noise, ADC noise) all affect the results, and a real MAX9814 may behave differently, particularly above the AGC threshold.
- The usable range is about **35–74 dBA**. Louder sounds are only flagged.
- Noise-like sounds have higher peaks than tones, so they should reach the AGC threshold at a lower average level and the real linear range depends on the sound. In the tests white noise at 75 dB SPL was still accurate while 90 dB SPL read 12.5 dB low; the exact onset was not measured.
- **A loud low-frequency sound can engage the AGC while the A-weighted reading stays in the valid range**, as in the 100 Hz case above (−7.4 dB, not flagged). The AGC reacts to the whole spectrum, but the reading is A-weighted.
- The A-weighting filter drifts at high frequencies because of the bilinear transform (−0.5 dB at 4 kHz, about −4 dB at 6 kHz).
- An Arduino Uno would not keep up with this 16 kHz floating-point chain in real time (rough estimate: several thousand clock cycles per sample against about 1000 available). The Uno is used for the simulation, where timing does not matter; real hardware needs a faster board with a 12-bit ADC, such as an ESP32, RP2040 or Uno R4 (not tested).
- The electret capsule's frequency response and directionality are not modelled.
- A standard 94 dB calibrator would drive the AGC at 50 dB gain, so calibrate with a reference sound level meter at about 70 dB instead.

## References and credits

- Analog Devices / Maxim, [MAX9814 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/max9814.pdf) (gain structure, AGC, noise)
- [Adafruit, MAX9814 AGC microphone amplifier guide](https://cdn-learn.adafruit.com/downloads/pdf/adafruit-agc-electret-microphone-amplifier-max9814.pdf) (breakout pin settings)
- [A-weighting wiki page](https://en.wikipedia.org/wiki/A-weighting) (A-weighting)
- [Microchip, ATmega328P datasheet](https://ww1.microchip.com/downloads/en/DeviceDoc/ATmega48A-PA-88A-PA-168A-PA-328-P-DS-DS40002061A.pdf) (ADC)
- Tools: Wokwi simulator, g++, Python (matplotlib)
- Development assistance: Claude (Anthropic), used for simulation code, research, README arrangement and grammar. I ran the simulations and reviewed the results myself.

## Next steps

- [ ] Flag windows where the raw output peaks reach the AGC threshold (catches the unflagged low-frequency case)
- [ ] Test a real MAX9814 breakout to replace the assumed values (compression slope, sensitivity, threshold)
- [ ] Port the signal chain to a 12-bit ADC board and compare 40 dB and 50 dB gain
- [ ] Measure real current draw to replace the power estimates
- [ ] Multi-node map (several sensors, heatmap of dBA)
