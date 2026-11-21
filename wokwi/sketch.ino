// ============================================================================
// MAX9814 noise mapper - Wokwi sketch for an Arduino Uno (VIRTUAL microphone)
// GENERATED FILE: do not edit by hand. Edit simulation/max9814_core.h or
// wokwi/glue.ino.in, then run:  python3 tools/build_sketch.py
//
// No sensor is connected. The MAX9814, electret capsule and Uno ADC are
// modelled in software (see README). Circuit: LEDs on pins 4 (green),
// 3 (yellow), 2 (red), each through a resistor to the LED, cathode to GND.
// ============================================================================

// max9814_core.h - MAX9814 behavioural model + dBA signal chain (master copy)
// Runs unchanged on a PC (test_host.cpp) and inside the Wokwi sketch.
// Rule for Arduino builds: every struct is defined BEFORE the first function.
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

// ------------------------------------------------------------------ glue ----
#define NLUT 24
const float LUT_IN[24]  = {-3.16f, -2.81f, -2.32f, -1.68f, -0.80f, 0.33f, 1.70f, 3.23f, 4.89f, 6.65f, 8.54f, 10.44f, 12.36f, 14.31f, 16.30f, 18.28f, 20.27f, 22.26f, 24.26f, 26.25f, 28.25f, 30.25f, 32.25f, 34.25f};
const float LUT_OUT[24] = {30.0f, 32.0f, 34.0f, 36.0f, 38.0f, 40.0f, 42.0f, 44.0f, 46.0f, 48.0f, 50.0f, 52.0f, 54.0f, 56.0f, 58.0f, 60.0f, 62.0f, 64.0f, 66.0f, 68.0f, 70.0f, 72.0f, 74.0f, 76.0f};

// Calibration table: measured level (dB re 1 count^2) -> true dBA, built by
// test_host for 50 dB gain, A/R 1:2000.

const int GREEN = 4, YELLOW = 3, RED = 2;
const float QUIET_DBA = 55, LOUD_DBA = 70, HYST = 2;
const uint8_t RECOVER_WINDOWS = 32;        // ~4 s: AGC release after a loud event (1:2000)
#define WIN_BLOCKS 32                      // 32 x 64 = 2048 samples = 128 ms per reading
#define NSCENES 5

// Scripted sound scenes: tone Hz, tone dB SPL, white-noise dB SPL, then readings per scene
const Scene SCENES[NSCENES] = {
  {500, 40, 42},      // quiet office
  {1000, 62, 50},     // conversation
  {200, 78, 66},      // busy street
  {1500, 95, -100},   // siren (inside the AGC plateau)
  {500, 40, 42}};     // quiet again: AGC is still recovering
const uint8_t WINS[NSCENES] = {10, 10, 10, 12, 44};
const char *NAMES[NSCENES] = {"quiet office", "conversation", "busy street", "siren", "quiet again"};

MicCfg cfg;
MicState mic;
Dsp dsp;
int16_t blockBuf[BLOCK];                   // the ONLY place raw ADC samples exist
int zone = 0;
uint8_t recoverLeft = 0;

void setZone(int z) {
  zone = z;
  digitalWrite(GREEN, z == 0); digitalWrite(YELLOW, z == 1); digitalWrite(RED, z == 2);
}

void setup() {
  Serial.begin(115200);
  pinMode(GREEN, OUTPUT); pinMode(YELLOW, OUTPUT); pinMode(RED, OUTPUT);
  cfgInit(&cfg, 50.0f, 2000.0f);           // GAIN pin to GND = 50 dB, A/R pin to VDD = 1:2000
  micInit(&mic, &cfg, 12345UL);
  dspInit(&dsp, &cfg);
  micSetScene(&mic, &cfg, &SCENES[0]);
  for (int b = 0; b < 16; b++) {           // warm up filters, then discard
    micFillBlock(&mic, &cfg, blockBuf, BLOCK);
    dspProcessBlock(&dsp, blockBuf, BLOCK);
    secureWipe(blockBuf, BLOCK);
  }
  dspTakeLevelDb(&dsp);
  Serial.println(F("Virtual MAX9814: 50 dB gain, A/R 1:2000, 10-bit ADC"));
  Serial.println(F("t_s,scene,true_dBA,est_dBA,status,zone"));
}

void loop() {
  static float t = 0;
  for (uint8_t s = 0; s < NSCENES; s++) {
    micSetScene(&mic, &cfg, &SCENES[s]);
    float tru = sceneTrueDba(&SCENES[s]);
    for (uint8_t w = 0; w < WINS[s]; w++) {
      for (int b = 0; b < WIN_BLOCKS; b++) {
        micFillBlock(&mic, &cfg, blockBuf, BLOCK);   // "ADC" fills the buffer
        dspProcessBlock(&dsp, blockBuf, BLOCK);      // A-weight + accumulate power
        secureWipe(blockBuf, BLOCK);                 // wipe immediately
      }
      float est = lutInterp(LUT_IN, LUT_OUT, NLUT, dspTakeLevelDb(&dsp));
      uint8_t st = levelStatus(est);                 // 0 ok, 1 low, 2 too loud for AGC range
      if (st == 2) recoverLeft = RECOVER_WINDOWS;    // gain is reduced and recovers slowly
      else if (recoverLeft > 0) recoverLeft--;
      bool trusted = (st == 0 && recoverLeft == 0);
      int z = zone;
      if (st == 2) z = 2;                            // can't measure it, but it is LOUD
      else if (trusted || st == 1) {
        if (est > LOUD_DBA + (zone >= 2 ? -HYST : HYST)) z = 2;
        else if (est > QUIET_DBA + (zone >= 1 ? -HYST : HYST)) z = 1;
        else z = 0;
      }
      setZone(z);
      t += 0.128f;
      Serial.print(t, 1); Serial.print(','); Serial.print(NAMES[s]); Serial.print(',');
      Serial.print(tru, 1); Serial.print(',');
      if (st == 2) Serial.print(F(">74")); else if (st == 1) Serial.print(F("<35")); else Serial.print(est, 1);
      Serial.print(',');
      Serial.print(st == 2 ? "HIGH" : recoverLeft > 0 ? "RECOVER" : st == 1 ? "LOW" : "OK");
      Serial.print(',');
      Serial.println(z == 0 ? "QUIET" : z == 1 ? "MODERATE" : "LOUD");
    }
  }
  t = 0;
}
