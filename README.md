# Self-Powered Noise Mapper

A compact, privacy-friendly noise level monitor built around an Arduino. It measures how loud a place is, shows the result on three LEDs (quiet / moderate / loud), and is designed to feed a larger noise map.

**Status: hardware prototype (KY-037) + software simulation (virtual INMP441).** The first hardware prototype used a KY-037 sound module, which proved inaccurate and unreliable. The calibrated dBA pipeline was therefore developed and validated in simulation before buying new hardware. **No real calibrated microphone has been tested yet.**

## Why this project

Typical noise sensors either record audio (a privacy problem) or give only an uncalibrated "loudness" number. This project aims to:

- report real **dBA** values (A-weighted sound level, close to how humans hear)
- **never store or transmit raw audio**, only one level number per window
- run on very little power, so it can eventually be battery or solar powered

Example uses: urban noise mapping, wildlife monitoring, home monitoring, finding places where noise is a nuisance.

## How it works

The measurement pipeline (`simulation/noise_core.h`, `simulation/noise_mapper_single.ino`):

1. Take microphone samples at 16 kHz.
2. Apply an **A-weighting filter** (3 cascaded biquads) to each sample.
3. Add each squared, filtered sample to a running power sum.
4. After one window (**2000 samples = 0.125 s**, i.e. the "Fast" time weighting), convert the mean power to dBA:
   `dBA = 94 + 10·log10(ms / ms94)`
   where `ms94` is the signal power the microphone produces for a 1 kHz tone at 94 dB SPL (its calibration value).
5. Set the LED zone (with hysteresis) and print only the resulting dBA value.

### Privacy: what the code does today and what it does not

- **Implemented (simulation):** samples are processed one at a time and only the running power sum survives a window. The Wokwi sketch keeps **no sample buffer at all**, so no raw audio is stored anywhere. Only one dBA number per window is printed.
- **Not yet implemented (real hardware):** a real I2S or ADC/DMA capture needs a sample buffer. `secureWipe()` in `noise_core.h` is written for that case (it zeroes a buffer in a way the compiler cannot optimise away), but it is **not called anywhere yet** because the simulation has no buffer to wipe. Wiring it into the real-hardware firmware is a next step.
- **Planned logging rate:** a real node should log about one value per second. The simulation prints one value per 0.125 s window only for demonstration.

## Repository contents

```
firmware/
  soundlvl.ino                 first prototype (KY-037, peak-to-peak, LEDs)
simulation/
  noise_mapper_single.ino      self-contained Wokwi sketch (virtual INMP441)
  noise_core.h                 reusable dBA engine + virtual microphone models
  test_host.cpp                PC test: A-weighting and level-sweep accuracy
project/
  sketch.ino                   identical copy of noise_mapper_single.ino for Wokwi import
  diagram.json                 Wokwi circuit (Uno + 3 LEDs with resistors)
docs/
  wiring-prototype.png         Wokwi wiring diagram of the KY-037 prototype
README.md
```

## Part 1: Hardware prototype (KY-037)

**Components:** Arduino Uno, breadboard, 3 LEDs (red, yellow, green), 3 × 1 kΩ resistors, KY-037 sound module, 9 V battery, jumper wires.

| KY-037 pin | Arduino Uno |
|---|---|
| AO (analog out) | A0 |
| + | 5 V |
| G | GND |

| LED | Arduino pin |
|---|---|
| Green (quiet) | D4 through 1 kΩ |
| Yellow (moderate) | D3 through 1 kΩ |
| Red (loud) | D2 through 1 kΩ |

Each LED cathode goes to GND.

![Wiring diagram](docs/wiring-prototype.png)

*Wokwi diagram of the prototype. A potentiometer stands in for the KY-037 (a real KY-037 connects AO to A0).*

![Wiring diagram](hardware/prototype-photo1.png)
![Wiring diagram](hardware/prototype-photo2.png)

*Photos of the working prototype.*

**How to use:** open `firmware/soundlvl.ino` in the Arduino IDE, select Arduino Uno, upload, and open the Serial Monitor at 9600 baud. Adjust `QUIET_THRESHOLD` and `LOUD_THRESHOLD` in the sketch to match your readings.

**Result:** `firmware/soundlvl.ino` measures the peak-to-peak ADC value over 50 ms and picks a zone. Testing showed that the KY-037 is not suitable:

- it outputs raw ADC counts, not dB, and its gain depends on a trim pot
- it is built to trigger on loud noises, not to measure levels
- readings are not repeatable between runs

This is why the project moved to a calibrated digital microphone.

## Part 2: Simulation with a virtual INMP441

No suitable INMP441 part exists in the simulator I used (Wokwi), so the microphone is **modelled in software** from its datasheet values:

| Parameter | INMP441 value used |
|---|---|
| Sensitivity | −26 dBFS at 94 dB SPL |
| Signal-to-noise ratio | 61 dBA (self-noise about 33 dBA) |
| Acoustic overload point | 120 dB SPL |
| Resolution | 24 bit |

The model generates the samples such a microphone would produce for a scripted sound scene, and these samples go through the same A-weighting and power-averaging code that real hardware would use. Swapping to a real microphone later means replacing the sample source.

**Run it in Wokwi:** create an Arduino Uno project, then paste `project/diagram.json` into its `diagram.json` tab and `project/sketch.ino` into `sketch.ino`. (Or add 3 LEDs with resistors on pins 4 (green), 3 (yellow), 2 (red) by hand.) No sensor is needed. The Serial Monitor shows lines like `46, 72.1, LOUD`.

**Run the accuracy tests on a PC:**

```
cd simulation
g++ -O2 -o test_host test_host.cpp -lm
./test_host
```

## Results (simulation)

> These numbers come from the same software model that generates the test signal, so they show that the filter and power math are implemented correctly. They do **not** prove accuracy of a real microphone.

**A-weighting accuracy** (80 dB SPL tone, INMP441 model):

| Frequency | Error vs. IEC A-weighting |
|---|---|
| 125 Hz | −0.12 dB |
| 250 Hz | −0.10 dB |
| 500 Hz | −0.07 dB |
| 1 kHz | 0.00 dB |
| 2 kHz | −0.01 dB |
| 4 kHz | −0.53 dB |

**Level sweep** (1 kHz tone, each microphone calibrated at 94 dB):

| True level (dBA) | INMP441 error | KY-037-like error* |
|---|---|---|
| 30 | +6.96 dB | +32.49 dB |
| 40 | +1.44 dB | +22.55 dB |
| 50 | +0.16 dB | +13.02 dB |
| 60 | 0.00 dB | +6.29 dB |
| 70 | 0.00 dB | +4.28 dB |
| 80 | 0.00 dB | +4.03 dB |
| 90 | 0.00 dB | +4.00 dB |
| 100 | 0.00 dB | +1.60 dB |
| 110 | 0.00 dB | −7.49 dB |

\*The KY-037 numbers are **assumptions**, not datasheet values (the module has no datasheet): 10-bit ADC with about 1 LSB noise, 4 dB gain error, clipping near 100 dB SPL. They illustrate the kind of failure seen in testing and should be replaced with measured values.

What the table shows: the INMP441 model is accurate above roughly 45 dB, and its error at 30 dB comes from its own noise floor. The KY-037-like model cannot see quiet sounds, has a constant gain error, and clips when loud.

## Project outcome and analysis

**Original goal:** a self-powered node that captures sound pressure levels as dBA, using short micro-windows, without saving raw audio.

**Achieved**
- A working A-weighted dBA pipeline (3 biquads, 16 kHz, 0.125 s windows) with no stored audio in the simulated version.
- A host-side test showing the filter follows the IEC A-curve within 0.1 dB up to 2 kHz and within 0.6 dB at 4 kHz.
- A working LED zone indicator with hysteresis.
- A documented hardware test showing why the KY-037 cannot measure dBA.

**Not achieved, and why**
- *Real calibrated measurement:* no digital or AGC-corrected microphone was tested on real hardware. Time and parts were limited, so the design was validated in simulation first.
- *Real buffer wipe:* the simulation has no capture buffer, so `secureWipe()` is not exercised yet.
- *Self-powered operation:* only a 9 V battery was used. No solar harvesting, power budget or sleep scheduling was built.
- *Noise map:* only a single node exists. There is no multi-node logging or map.
- *MAX9814:* the original brief named this microphone. It was not tested. If it is used later, its automatic gain control must be fixed or limited (gain pin, threshold, attack/release), otherwise it will distort absolute dBA at high levels. <!-- TODO: state your actual reason for choosing INMP441 over MAX9814 -->

**What I would do with more time or resources**
- Port the engine to an ESP32 with I2S and a real INMP441, and test with a real buffer and `secureWipe()`.
- Calibrate against a 94 dB @ 1 kHz calibrator or a reference sound level meter, and plot measured versus reference dBA from 40–100 dBA.
- Replace the KY-037 assumptions with measured values.
- Add duty cycling and a solar or supercapacitor power budget.
- Build several nodes and a dBA heatmap.

The original proposal is in `proposal/` <!-- TODO: add proposal file and fix this link -->.

## Privacy

- Only one dBA value per window is printed or stored. No raw audio is saved or transmitted.
- The simulated version keeps no sample buffer; only a running power sum exists during a window.
- Real-hardware firmware (not yet written) must zero its capture buffer after each window and should log no faster than about once per second. Level-only values at that rate cannot be turned back into intelligible speech.

## Limitations

- Everything in Part 2 is **simulated**. No real INMP441 or MAX9814 has been tested yet, and the simulation test uses the same model for generation and measurement.
- The A-weighting filter drifts at high frequencies because of the bilinear transform: about −0.5 dB at 4 kHz and about −4 dB at 6 kHz (within 0.1 dB below 2 kHz).
- The KY-037 model is an assumption, as noted above.
- An Arduino Uno has only 2 KB of RAM and no floating-point hardware, so real 16 kHz processing needs an ESP32-class board. The simulation sketch is a demonstration of the algorithm, not a real-time capture.
- There are no custom 3D-printed or mechanical parts in this project yet, so there are no CAD files.
- Absolute accuracy of a real build must be verified with a calibrator or reference sound level meter.

## Next steps

- [ ] Replace the assumed KY-037 values with measured ones
- [ ] ESP32 version using the I2S interface (`i2s_read`) for a real INMP441
- [ ] Call `secureWipe()` on the real capture buffer after every window
- [ ] Calibrate against a 94 dB reference source
- [ ] Power budget and duty cycling for battery/solar operation
- [ ] Multi-node map (several sensors, heatmap of dBA)
- [ ] Add photos of the build and a schematic for the target design
