// noise_core.h - hardware-independent dBA engine + virtual microphone models
// Same code runs on Arduino/ESP32 (Wokwi) and on a PC (test_host.cpp).
#pragma once
#include <math.h>
#include <stdint.h>

// ---------------------------------------------------------------- A-weighting
// 3 biquads, fs = 16 kHz, normalised to 0 dB at 1 kHz (generated with scipy).
// Accuracy vs IEC curve: within 0.1 dB up to 2 kHz, -0.5 dB @4k, -4 dB @6k
// (bilinear-transform warping; a known limitation - report it).
#define FS_HZ 16000.0f
struct Biquad { float b0, b1, b2, a1, a2, z1, z2; };

static Biquad AW[3] = {
  {0.529092774f,  1.058185549f, 0.529092774f,  0.821563818f, 0.168741777f, 0, 0},
  {1.0f, -2.0f, 1.0f, -1.705509634f, 0.715987575f, 0, 0},
  {1.0f, -2.0f, 1.0f, -1.983886757f, 0.983951666f, 0, 0}};

inline float biquadStep(Biquad &s, float x) {        // transposed direct form II
  float y = s.b0 * x + s.z1;
  s.z1 = s.b1 * x - s.a1 * y + s.z2;
  s.z2 = s.b2 * x - s.a2 * y;
  return y;
}
inline float aWeight(float x) {
  for (int i = 0; i < 3; i++) x = biquadStep(AW[i], x);
  return x;
}

// ------------------------------------------------------------- Leq accumulator
// Only two numbers survive a window: sum of squares and a count. No audio kept.
struct LeqAcc { double sumSq = 0; uint32_t n = 0; };

// Full-scale reference: a 1 kHz tone at 94 dB SPL reads MS94 (power in FS^2).
// INMP441: sensitivity -26 dBFS @ 94 dB SPL  ->  amplitude 0.0501 FS.
// Each mic is calibrated at 94 dB with ITS OWN sensitivity (like a real calibrator).
inline float ms94(float sensDbfs) { float a = powf(10.0f, sensDbfs / 20.0f); return a * a / 2.0f; }
inline float leqToDbA(const LeqAcc &a, float sensDbfs) {
  float ms = (float)(a.sumSq / (a.n ? a.n : 1)) + 1e-20f;
  return 94.0f + 10.0f * log10f(ms / ms94(sensDbfs));
}

// Privacy: wipe that the compiler cannot optimise away.
inline void secureWipe(volatile float *p, int n) { for (int i = 0; i < n; i++) p[i] = 0.0f; }

// ------------------------------------------------------------ virtual mic model
// Turns a "true acoustic scene" (tone SPL + broadband SPL) into ADC samples.
struct MicModel {
  const char *name;
  float sensDbfs;      // sensitivity: dBFS at 94 dB SPL, 1 kHz
  float noiseDbA;      // self-noise as equivalent input level (dBA SPL)
  float clipDbSpl;     // acoustic overload point
  int   bits;          // effective resolution
  float offsetDb;      // fixed gain error (calibration drift), dB
  float adcNoiseLsb;   // ADC/front-end noise in LSB rms (acts as dither)
};
// INMP441 numbers are from its datasheet (sens -26 dBFS, SNR 61 dBA, AOP 120 dB).
// KY-037 numbers are ILLUSTRATIVE ASSUMPTIONS (no datasheet): 10-bit ADC with
// ~1 LSB noise, +4 dB gain error, clips at ~100 dB SPL. Replace them with values you measure.
static const MicModel MIC_INMP441 = {"INMP441", -26.0f, 33.0f, 120.0f, 24, 0.0f, 0.0f};
static const MicModel MIC_KY037   = {"KY-037*", -20.0f, 50.0f, 100.0f, 10, 4.0f, 1.0f};

struct Rng {                                   // tiny portable RNG (no stdlib)
  uint32_t s = 2463534242u;
  inline uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  inline float uni() { return (next() >> 8) * (1.0f / 16777216.0f); }
  inline float gauss() { float u = uni() + 1e-7f, v = uni(); return sqrtf(-2.0f * logf(u)) * cosf(6.2831853f * v); }
};

// White-noise power gain of the A filter at 16 kHz (computed offline) so the
// noise floor reads the datasheet dBA value *after* weighting.
#define A_WHITE_GAIN 0.7483f

struct VirtualMic {
  MicModel m; Rng rng; float phase = 0;
  explicit VirtualMic(const MicModel &mm) : m(mm) {}

  // toneHz/toneSpl: dominant source; bandSpl: broadband (white) background SPL
  float sample(float toneHz, float toneSpl, float bandSpl) {
    float one = powf(10.0f, m.sensDbfs / 20.0f);                  // FS amp @94 dB
    float aTone = one * powf(10.0f, (toneSpl + m.offsetDb - 94.0f) / 20.0f);
    float rmsBand = sqrtf(2.0f) * one / 1.4142f *                 // rms @94 dB
                    powf(10.0f, (bandSpl + m.offsetDb - 94.0f) / 20.0f);
    float rmsNoise = sqrtf(2.0f) * one / 1.4142f *
                    powf(10.0f, (m.noiseDbA - 94.0f) / 20.0f) / sqrtf(A_WHITE_GAIN);
    phase += 6.2831853f * toneHz / FS_HZ; if (phase > 6.2831853f) phase -= 6.2831853f;
    float x = aTone * sinf(phase) + rmsBand * rng.gauss() + rmsNoise * rng.gauss();
    float fsClip = one * powf(10.0f, (m.clipDbSpl - 94.0f) / 20.0f) ;  // acoustic overload
    if (fsClip > 1.0f) fsClip = 1.0f;
    if (x >  fsClip) x =  fsClip;
    if (x < -fsClip) x = -fsClip;
    float q = (float)((int32_t)1 << (m.bits - 1));                // quantise
    x += m.adcNoiseLsb * rng.gauss() / q;                          // ADC noise / dither
    return roundf(x * q) / q;
  }
};
