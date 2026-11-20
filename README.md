# Self-Powered Noise Mapper

A compact, privacy-friendly noise level monitor built around an Arduino. It measures how loud a place is, shows the result on three LEDs (quiet / moderate / loud), and is designed to feed a larger noise map.

**Status: prototype + simulation.** The first hardware prototype used a KY-037 sound module, which proved inaccurate and unreliable, so the project now validates a better design (an INMP441 digital MEMS microphone with A-weighted dBA output) in simulation before any new hardware is bought.

## Why this project

Typical noise sensors either record audio (a privacy problem) or give only an uncalibrated "loudness" number. This project aims to:

- report real **dBA** values (A-weighted sound level, close to how humans hear)
- **never store or transmit raw audio**, only one number per second
- run on very little power, so it can be battery or solar powered

Example uses: urban noise mapping, wildlife monitoring, home monitoring, finding places where noise is a nuisance.

## How it works

For every short block of microphone samples the firmware does this, in place:

1. Read a small block of samples (64 at 16 kHz).
2. Apply an **A-weighting filter** (3 cascaded biquads, 16 kHz).
3. Add the squared values to a running power sum.
4. **Wipe the sample buffer immediately.**
5. Every window, convert the average power to dBA: `dBA = 94 + 10·log10(ms / ms94)`, where `ms94` is the calibration value of the microphone at 94 dB SPL.
6. Light the LED zone and print only the resulting dBA value.

Raw audio never leaves the sample buffer, and the buffer exists for only a few milliseconds. In the simulated version it is the only place where samples live.

## Repository contents

```
firmware/
  soundlvl.ino                 first prototype (KY-037, peak-to-peak, LEDs)
simulation/
  noise_mapper_single.ino      self-contained Wokwi sketch (virtual INMP441)
  noise_core.h                 reusable dBA engine + virtual microphone models
  test_host.cpp                PC test: A-weighting and level-sweep accuracy
project/
  sketch.ino                   copy of noise_mapper_single.ino for Wokwi import
  diagram.json                 Wokwi circuit (Uno + 3 LEDs with resistors)
docs/
  wiring-prototype.png         wiring diagram of the KY-037 prototype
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

The model generates the samples such a microphone would produce for a scripted sound scene, and these samples go through the same A-weighting, power averaging and buffer-wipe code that real hardware would use. Swapping to a real microphone later only means replacing the sample source.

**Run it in Wokwi:** create an Arduino Uno project, then paste `project/diagram.json` into its `diagram.json` tab and `project/sketch.ino` into `sketch.ino`. (Or add 3 LEDs with resistors on pins 4 (green), 3 (yellow), 2 (red) by hand.) No sensor is needed. The Serial Monitor shows lines like `46, 72.1, LOUD`.

**Run the accuracy tests on a PC:**

```
cd simulation
g++ -O2 -o test_host test_host.cpp -lm
./test_host
```

## Results (simulation)

**A-weighting accuracy** (80 dB SPL tone, INMP441 model):

| Frequency | Error vs. IEC A-weighting |
|---|---|
| 125 Hz | −0.11 dB |
| 250 Hz | −0.10 dB |
| 500 Hz | −0.07 dB |
| 1 kHz | 0.00 dB |
| 2 kHz | −0.01 dB |
| 4 kHz | −0.53 dB |

**Level sweep** (1 kHz tone, each microphone calibrated at 94 dB):

| True level (dBA) | INMP441 error | KY-037-like error* |
|---|---|---|
| 30 | +7.0 dB | +32.5 dB |
| 40 | +1.4 dB | +22.6 dB |
| 50 | +0.2 dB | +13.0 dB |
| 60 | 0.0 dB | +6.3 dB |
| 70 | 0.0 dB | +4.3 dB |
| 80 | 0.0 dB | +4.0 dB |
| 90 | 0.0 dB | +4.0 dB |
| 100 | 0.0 dB | +1.6 dB |
| 110 | 0.0 dB | −7.5 dB |

\*The KY-037 numbers are **assumptions**, not datasheet values (the module has no datasheet): 10-bit ADC with about 1 LSB noise, 4 dB gain error, clipping near 100 dB SPL. They are meant to show the kind of failure seen in testing and should be replaced with measured values.

What the table shows: the INMP441 model is accurate above roughly 45 dB, and its error at 30 dB comes from its own noise floor. The KY-037-like model cannot see quiet sounds, has a constant gain error, and clips when loud.

## Privacy

- Only one dBA value per window is printed or stored.
- No audio buffer is kept; the sample block is wiped after each use.
- Output windows are short and level-only, so speech cannot be recovered from them.

## Limitations

- Everything in Part 2 is **simulated**. No real INMP441 has been tested yet.
- The A-weighting filter drifts at high frequencies because of the bilinear transform: about −0.5 dB at 4 kHz and about −4 dB at 6 kHz (it is accurate to within 0.1 dB below 2 kHz).
- The KY-037 model is an assumption, as noted above.
- An Arduino Uno has only 2 KB of RAM and no floating-point hardware, so real 16 kHz processing needs an ESP32-class board.
- Absolute accuracy of a real build must be verified with a calibrator or reference sound level meter.

## Next steps

- [ ] Replace the assumed KY-037 values with measured ones
- [ ] ESP32 version using the I2S interface (`i2s_read`) for a real INMP441
- [ ] Calibrate against a 94 dB reference source
- [ ] Power budget and duty cycling for battery/solar operation
- [ ] Multi-node map (several sensors, heatmap of dBA)
