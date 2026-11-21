// max9814_core.h - MAX9814 behavioural model + dBA signal chain (master copy)
// Runs unchanged on a PC (test_host.cpp) and inside the Wokwi sketch.
// Rule for Arduino builds: every struct is defined BEFORE the first function.
#ifndef MAX9814_CORE_H
#define MAX9814_CORE_H
#include <math.h>
#include <stdint.h>

#define FS_HZ 16000.0f          // sample rate of the whole chain
#define BLOCK 64                // samples per block (buffer that gets wiped)
#define A_WHITE_GAIN 0.7483f    // power gain of the A filter for white noise
#define VALID_MIN_DBA 35.0f     // below this the reading is just the noise floor
#define VALID_MAX_DBA 74.0f     // above this the AGC is (or may be) compressing

// ----------------------------------------------------------------- types
struct Biquad { float b0, b1, b2, a1, a2, z1, z2; };

// MAX9814 + electret capsule + ADC. See README for which values are datasheet
// numbers and which are ASSUMPTIONS.
struct MicCfg {
  float gainDb;       // max gain with AGC off: 40, 50 or 60 dB   (datasheet)
  float thrVpp;       // AGC threshold, output Vp-p (VTH = thr/2) (datasheet)
  float attackMs;     // attack time, 1.1 ms for CCT = 470 nF     (datasheet)
  float holdMs;       // fixed 30 ms hold                         (datasheet)
  float ratio;        // release = ratio * attack: 500/2000/4000  (datasheet)
  float agcRangeDb;   // VGA swings 20 dB -> 0 dB                 (datasheet)
  float compRatio;    // slope above threshold, ASSUMED 10:1
  float sensDbvPa;    // electret sensitivity, ASSUMED -44 dBV/Pa
  float micNoiseDba;  // capsule self-noise, ASSUMED 33 dBA
  float ampNoiseNv;   // input noise density, 30 nV/rtHz          (datasheet)
  float biasV;        // output DC bias, 1.25 V                   (datasheet)
  float clipV;        // output swing +-1 V (2 Vpp)               (datasheet)
  float adcVref;      // Uno: 5 V
  float adcNoiseLsb;  // ADC noise, ASSUMED 0.5 LSB rms
  int   adcBits;      // Uno: 10
  uint8_t agcOn;
};

struct Scene { float toneHz, toneSpl, bandSpl; };   // physical sound, unweighted dB SPL

struct MicState {
  uint32_t rng;
  float c, s, cw, sw;          // tone phasor
  float toneAmpV, noiseRmsV;   // input-referred volts for current scene
  float env, gain;             // AGC peak detector and gain factor (<= 1)
  float gMax, aA, aR, thrPk;
  int   hold, holdLen;
  uint8_t tick;
};

struct Dsp { Biquad aw[3]; float dc; float sumSq; uint32_t n; };

// ------------------------------------------------------------- random numbers
static inline float micUni(MicState *m) {
  m->rng = m->rng * 1664525UL + 1013904223UL;
  return (m->rng >> 16) * (1.0f / 65536.0f);
}
static inline float micGauss(MicState *m) {          // sum of 4 uniforms, std = 1
  return (micUni(m) + micUni(m) + micUni(m) + micUni(m) - 2.0f) * 1.7320508f;
}

// ------------------------------------------------------------ MAX9814 model
void cfgInit(MicCfg *c, float gainDb, float ratio) {
  c->gainDb = gainDb;  c->thrVpp = 1.4f;  c->attackMs = 1.1f;  c->holdMs = 30.0f;
  c->ratio = ratio;    c->agcRangeDb = 20.0f;  c->compRatio = 10.0f;
  c->sensDbvPa = -44.0f;  c->micNoiseDba = 33.0f;  c->ampNoiseNv = 30.0f;
  c->biasV = 1.25f;    c->clipV = 1.0f;
  c->adcVref = 5.0f;   c->adcNoiseLsb = 0.5f;  c->adcBits = 10;  c->agcOn = 1;
}

void micInit(MicState *m, const MicCfg *c, uint32_t seed) {
  m->rng = seed;  m->c = 1.0f;  m->s = 0.0f;  m->cw = 1.0f;  m->sw = 0.0f;
  m->toneAmpV = 0;  m->noiseRmsV = 0;
  m->env = 0;  m->gain = 1.0f;  m->tick = 0;
  m->gMax = pow(10.0, c->gainDb / 20.0);
  float atk = c->attackMs * 1e-3f;
  m->aA = 1.0f - exp(-1.0 / (FS_HZ * atk));
  m->aR = 1.0f - exp(-1.0 / (FS_HZ * atk * c->ratio));
  m->thrPk = c->thrVpp * 0.5f;
  m->holdLen = (int)(c->holdMs * FS_HZ / 1000.0f);  m->hold = 0;
}

// Convert a physical scene to input-referred volts (done once per scene).
void micSetScene(MicState *m, const MicCfg *c, const Scene *sc) {
  float sens = pow(10.0, c->sensDbvPa / 20.0);                 // V per Pa
  float pTone = (sc->toneSpl > -50) ? 1.41421356f * 20e-6f * pow(10.0, sc->toneSpl / 20.0) : 0;
  float pBand = (sc->bandSpl > -50) ? 20e-6f * pow(10.0, sc->bandSpl / 20.0) : 0;
  float pMic  = 20e-6f * pow(10.0, c->micNoiseDba / 20.0) / sqrt(A_WHITE_GAIN);
  float vBand = pBand * sens, vMic = pMic * sens;
  float vAmp  = c->ampNoiseNv * 1e-9f * sqrt(FS_HZ * 0.5f);    // 0 .. 8 kHz
  m->toneAmpV  = pTone * sens;
  m->noiseRmsV = sqrt(vBand * vBand + vMic * vMic + vAmp * vAmp);
  float w = 6.2831853f * sc->toneHz / FS_HZ;
  m->cw = cos(w);  m->sw = sin(w);
}

// One ADC sample (counts), exactly what analogRead() would deliver.
int micSample(MicState *m, const MicCfg *c) {
  float x = m->toneAmpV * m->s + m->noiseRmsV * micGauss(m);
  float c2 = m->c * m->cw - m->s * m->sw;                      // advance tone
  m->s = m->s * m->cw + m->c * m->sw;  m->c = c2;

  float y0 = x * m->gMax;                                      // gain with AGC off
  if (c->agcOn) {
    float ay = (y0 < 0) ? -y0 : y0;
    if (ay > m->env)      { m->env += (ay - m->env) * m->aA;  m->hold = m->holdLen; }
    else if (m->hold > 0) { m->hold--; }
    else                  { m->env -= m->env * m->aR; }
    if ((m->tick++ & 15) == 0) {                               // update gain every 1 ms
      float gred = 0;
      if (m->env > 1e-6f) {
        float ex = 20.0f * log10(m->env / m->thrPk);           // dB above threshold
        if (ex > 0) {
          gred = (1.0f - 1.0f / c->compRatio) * ex;
          if (gred > c->agcRangeDb) gred = c->agcRangeDb;      // VGA runs out of range
        }
      }
      m->gain = pow(10.0, -gred / 20.0);
    }
  }
  float v = y0 * m->gain;
  if (v >  c->clipV) v =  c->clipV;                            // output stage limit
  if (v < -c->clipV) v = -c->clipV;
  v += c->biasV;

  float full = (float)((long)1 << c->adcBits);
  float a = v / c->adcVref * full + (micUni(m) - 0.5f) * 3.4641f * c->adcNoiseLsb;
  long q = (long)floor(a);
  if (q < 0) q = 0;
  if (q > (long)full - 1) q = (long)full - 1;
  return (int)q;
}

// ------------------------------------------------------------------- DSP
void dspInit(Dsp *d, const MicCfg *c) {
  const float k[3][5] = {
    {0.529092774f,  1.058185549f, 0.529092774f,  0.821563818f, 0.168741777f},
    {1.0f, -2.0f, 1.0f, -1.705509634f, 0.715987575f},
    {1.0f, -2.0f, 1.0f, -1.983886757f, 0.983951666f}};
  for (int i = 0; i < 3; i++) {
    d->aw[i].b0 = k[i][0]; d->aw[i].b1 = k[i][1]; d->aw[i].b2 = k[i][2];
    d->aw[i].a1 = k[i][3]; d->aw[i].a2 = k[i][4]; d->aw[i].z1 = 0; d->aw[i].z2 = 0;
  }
  d->dc = c->biasV / c->adcVref * (float)((long)1 << c->adcBits);
  d->sumSq = 0;  d->n = 0;
}

// counts -> remove DC -> A-weighting. Returns the weighted AC value in counts.
float dspSample(Dsp *d, int counts) {
  float x = (float)counts - d->dc;
  d->dc += x * (1.0f / 1024.0f);
  for (int i = 0; i < 3; i++) {
    Biquad *s = &d->aw[i];
    float y = s->b0 * x + s->z1;
    s->z1 = s->b1 * x - s->a1 * y + s->z2;
    s->z2 = s->b2 * x - s->a2 * y;
    x = y;
  }
  return x;
}

void  micFillBlock(MicState *m, const MicCfg *c, int16_t *buf, int n) {
  for (int i = 0; i < n; i++) buf[i] = (int16_t)micSample(m, c);
}
void  dspProcessBlock(Dsp *d, const int16_t *buf, int n) {
  for (int i = 0; i < n; i++) { float y = dspSample(d, buf[i]); d->sumSq += y * y; d->n++; }
}
void  secureWipe(volatile int16_t *buf, int n) { for (int i = 0; i < n; i++) buf[i] = 0; }

// Measured level in dB re 1 count^2 (A-weighted AC power), then reset the window.
float dspTakeLevelDb(Dsp *d) {
  float ms = d->sumSq / (float)(d->n ? d->n : 1);
  d->sumSq = 0;  d->n = 0;
  return 10.0f * log10(ms + 1e-9f);
}

// --------------------------------------------------- calibration look-up table
float lutInterp(const float *xin, const float *yout, int n, float x) {
  if (x <= xin[0]) return yout[0];
  if (x >= xin[n - 1]) return yout[n - 1];
  for (int i = 1; i < n; i++)
    if (x <= xin[i]) return yout[i - 1] + (yout[i] - yout[i - 1]) * (x - xin[i - 1]) / (xin[i] - xin[i - 1]);
  return yout[n - 1];
}

// 0 = reading valid, 1 = below noise floor, 2 = above the usable range (AGC active)
uint8_t levelStatus(float estDba) {
  if (estDba < VALID_MIN_DBA) return 1;
  if (estDba > VALID_MAX_DBA) return 2;
  return 0;
}

// ------------------------------------------------ reference ("true") levels
float aWeightDb(float f) {                       // IEC 61672 A curve, 0 dB at 1 kHz
  double f2 = (double)f * f;
  double r = (12194.0 * 12194.0 * f2 * f2) /
             ((f2 + 20.6 * 20.6) * sqrt((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) * (f2 + 12194.0 * 12194.0));
  return (float)(20.0 * log10(r) + 1.9997);
}
float sceneTrueDba(const Scene *sc) {            // acoustic level, excluding mic self-noise
  float p = 0;
  if (sc->toneSpl > -50) p += pow(10.0, (sc->toneSpl + aWeightDb(sc->toneHz)) / 10.0);
  if (sc->bandSpl > -50) p += pow(10.0, (sc->bandSpl + 10.0 * log10(A_WHITE_GAIN)) / 10.0);
  return (float)(10.0 * log10(p + 1e-12));
}
#endif
