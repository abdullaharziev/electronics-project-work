// test_host.cpp - validation of the MAX9814 dBA chain
// Build:  g++ -O2 -o test_host test_host.cpp -lm
// Run:    mkdir -p results && ./test_host          (prints tables, writes results/*.csv)
#include <stdio.h>
#include <string.h>
#include "max9814_core.h"

static int16_t buf[BLOCK];
#define NLUT 41                    // 30..110 dB in 2 dB steps
struct Lut { float in[NLUT], out[NLUT]; };
#define WIN_BLOCKS 32                       // 32 x 64 = 2048 samples = 128 ms per reading
#define RATIO 2000.0f                       // A/R pin tied to VDD -> 1:2000

static void runBlocks(MicState *m, const MicCfg *c, Dsp *d, int nBlocks) {
  for (int i = 0; i < nBlocks; i++) {
    micFillBlock(m, c, buf, BLOCK);          // "ADC" fills the buffer
    dspProcessBlock(d, buf, BLOCK);          // process it
    secureWipe(buf, BLOCK);                  // wipe it
  }
}

// Steady scene -> measured level (dB re 1 count^2), after a warm-up.
static float measureSteady(const MicCfg &cfg, Scene sc, float warmS = 0.5f, float measS = 0.5f,
                           uint32_t seed = 12345) {
  MicCfg c = cfg; MicState m; Dsp d;
  micInit(&m, &c, seed); dspInit(&d, &c); micSetScene(&m, &c, &sc);
  runBlocks(&m, &c, &d, (int)(warmS * FS_HZ / BLOCK));
  d.sumSq = 0; d.n = 0;
  runBlocks(&m, &c, &d, (int)(measS * FS_HZ / BLOCK));
  return dspTakeLevelDb(&d);
}

// Calibration run: 1 kHz tone at 30..110 dB SPL in 2 dB steps.
static void buildLut(const MicCfg &c, Lut *lut) {
  for (int i = 0; i < NLUT; i++) {
    Scene sc = {1000.0f, 30.0f + 2.0f * i, -100.0f};
    lut->in[i] = measureSteady(c, sc);
    lut->out[i] = sceneTrueDba(&sc);
    if (i > 0 && lut->in[i] <= lut->in[i - 1]) printf("  note: table not invertible at %.0f dB (output clipping)\n", lut->out[i]);
  }
}
static float estimate(const MicCfg &c, const Lut &lut, Scene sc, float warmS = 1.5f, float measS = 1.0f) {
  return lutInterp(lut.in, lut.out, NLUT, measureSteady(c, sc, warmS, measS));
}
static MicCfg makeCfg(float gainDb, int bits = 10) {
  MicCfg c; cfgInit(&c, gainDb, RATIO); c.adcBits = bits; return c;
}

int main() {
  FILE *f;

  // ---------------------------------------------------------------- TEST 1
  printf("TEST 1: A-weighting filter accuracy (AGC off, 40 dB gain, 85 dB SPL tone, 1-point cal at 1 kHz)\n");
  {
    MicCfg c = makeCfg(40); c.agcOn = 0;
    float ref = measureSteady(c, {1000, 85, -100});
    float fr[] = {63, 125, 250, 500, 1000, 2000, 4000};
    for (int i = 0; i < 7; i++) {
      float meas = measureSteady(c, {fr[i], 85, -100});
      float est = 85.0f + (meas - ref);                      // relative to 1 kHz
      float tru = 85.0f + aWeightDb(fr[i]);
      printf("  %5.0f Hz  expected %6.1f dBA  measured %6.1f  error %+5.2f dB\n", fr[i], tru, est, est - tru);
    }
  }

  // ---------------------------------------------------------------- TEST 2
  printf("\nTEST 2: gain setting study (1 kHz tone, 1-point calibration at 70 dB SPL, error in dB)\n");
  printf("  true dBA |  40 dB gain |  50 dB gain |  60 dB gain\n");
  float gains[3] = {40, 50, 60};
  {
    float off[3];
    for (int g = 0; g < 3; g++) { MicCfg c = makeCfg(gains[g]); off[g] = 70.0f - measureSteady(c, {1000, 70, -100}); }
    for (float L = 30; L <= 110; L += 10) {
      printf("  %7.0f  ", L);
      for (int g = 0; g < 3; g++) {
        MicCfg c = makeCfg(gains[g]);
        float est = measureSteady(c, {1000, L, -100}) + off[g];
        printf("| %+9.2f   ", est - L);
      }
      printf("\n");
    }
    printf("  Noise floor (silence, reads as dBA after 1-point cal):\n");
    for (int bits = 10; bits <= 12; bits += 2) {
      printf("    %2d-bit ADC: ", bits);
      for (int g = 0; g < 3; g++) {
        MicCfg c = makeCfg(gains[g], bits);
        float o = 70.0f - measureSteady(c, {1000, 70, -100});
        printf("%2.0f dB gain -> %5.1f dBA   ", gains[g], measureSteady(c, {1000, -100, -100}) + o);
      }
      printf("\n");
    }
    // CSV for plotting: measured level and errors at 1 dB steps
    Lut lut[3];
    for (int g = 0; g < 3; g++) { MicCfg c = makeCfg(gains[g]); buildLut(c, &lut[g]); }
    f = fopen("results/transfer.csv", "w");
    fprintf(f, "spl,gain_db,meas_db,err_1pt,err_lut\n");
    for (int g = 0; g < 3; g++) {
      MicCfg c = makeCfg(gains[g]);
      for (int L = 25; L <= 115; L++) {
        float meas = measureSteady(c, {1000, (float)L, -100}, 0.4f, 0.3f);
        fprintf(f, "%d,%.0f,%.3f,%.3f,%.3f\n", L, gains[g], meas, (meas + off[g]) - L,
                lutInterp(lut[g].in, lut[g].out, NLUT, meas) - L);
      }
    }
    fclose(f);
  }

  // ------------------------------------------------- chosen design: 50 dB, 1:2000
  MicCfg cfg = makeCfg(50);
  Lut lut; buildLut(cfg, &lut);
  printf("\nCALIBRATION TABLE (50 dB gain, A/R 1:2000) - paste into the sketch:\n  in : ");
  for (int i = 0; i < NLUT; i++) printf("%.2f%s", lut.in[i], i < NLUT - 1 ? "f, " : "f\n");
  printf("  out: ");
  for (int i = 0; i < NLUT; i++) printf("%.1f%s", lut.out[i], i < NLUT - 1 ? "f, " : "f\n");
  f = fopen("results/lut.txt", "w");
  const int NSK = 24;                       // sketch table covers 30..76 dB only (valid range + margin)
  fprintf(f, "#define NLUT %d\n", NSK);
  fprintf(f, "const float LUT_IN[%d]  = {", NSK);
  for (int i = 0; i < NSK; i++) fprintf(f, "%.2ff%s", lut.in[i], i < NSK - 1 ? ", " : "};\n");
  fprintf(f, "const float LUT_OUT[%d] = {", NSK);
  for (int i = 0; i < NSK; i++) fprintf(f, "%.1ff%s", lut.out[i], i < NSK - 1 ? ", " : "};\n");
  fclose(f);

  // ---------------------------------------------------------------- TEST 3
  printf("\nTEST 3: calibrated accuracy at levels BETWEEN calibration points (1 kHz tone)\n");
  printf("  true dBA | estimate | error\n");
  for (float L = 31; L <= 107; L += 5) {
    float e = estimate(cfg, lut, {1000, L, -100});
    printf("  %7.0f  | %7.1f  | %+6.2f\n", L, e, e - L);
  }

  // ---------------------------------------------------------------- TEST 4
  printf("\nTEST 4: signals the calibration never saw (same LUT)\n");
  printf("  %-34s true dBA | estimate | error   (valid range %.0f..%.0f dBA)\n", "scene", VALID_MIN_DBA, VALID_MAX_DBA);
  struct { const char *name; Scene sc; } cases[] = {
    {"200 Hz tone, 60 dB SPL",            {200, 60, -100}},
    {"200 Hz tone, 80 dB SPL",            {200, 80, -100}},
    {"500 Hz tone, 70 dB SPL",            {500, 70, -100}},
    {"2 kHz tone, 70 dB SPL",             {2000, 70, -100}},
    {"4 kHz tone, 70 dB SPL",             {4000, 70, -100}},
    {"white noise 60 dB SPL",             {1000, -100, 60}},
    {"white noise 75 dB SPL",             {1000, -100, 75}},
    {"white noise 90 dB SPL",             {1000, -100, 90}},
    {"siren 1.5 kHz tone, 95 dB SPL",     {1500, 95, -100}},
  };
  for (int i = 0; i < 9; i++) {
    float tru = sceneTrueDba(&cases[i].sc), e = estimate(cfg, lut, cases[i].sc);
    printf("  %-34s %7.1f  | %7.1f  | %+6.2f   %s\n", cases[i].name, tru, e, e - tru, levelStatus(e) == 0 ? "" : "<- flagged (outside valid range)");
  }
  {   // loud low-frequency rumble + quiet speech-band tone (two tones: run by hand)
    MicCfg c = cfg; MicState m; Dsp d;
    micInit(&m, &c, 777); dspInit(&d, &c);
    // rumble: 100 Hz at 90 dB SPL through the tone path; speech tone added as band noise
    Scene sc = {100, 90, 52};
    micSetScene(&m, &c, &sc);
    runBlocks(&m, &c, &d, (int)(1.5f * FS_HZ / BLOCK)); d.sumSq = 0; d.n = 0;
    runBlocks(&m, &c, &d, (int)(1.0f * FS_HZ / BLOCK));
    float e = lutInterp(lut.in, lut.out, NLUT, dspTakeLevelDb(&d)), tru = sceneTrueDba(&sc);
    printf("  %-34s %7.1f  | %7.1f  | %+6.2f\n", "100 Hz 90 dB + white 52 dB", tru, e, e - tru);
  }

  // ---------------------------------------------------------------- TEST 5
  printf("\nTEST 5: unit-to-unit variation (nominal LUT, 1 kHz tone)\n");
  printf("  error in dB; 'recal' = one-point correction at 70 dB, no-recal first\n");
  float lv[] = {50, 60, 70, 80, 90, 100};
  struct { const char *name; float dSens, dThr; } vars[] = {
    {"nominal",              0,  0}, {"mic sensitivity -2 dB", -2, 0}, {"mic sensitivity +2 dB", 2, 0},
    {"AGC threshold -1 dB",  0, -1}, {"AGC threshold +1 dB",   0, 1}};
  printf("  %-24s mode    ", "unit");
  for (int i = 0; i < 6; i++) printf("%6.0f ", lv[i]);
  printf("   (true dBA)\n");
  for (int v = 0; v < 5; v++) {
    MicCfg c = cfg; c.sensDbvPa += vars[v].dSens; c.thrVpp *= pow(10.0, vars[v].dThr / 20.0);
    float e70 = estimate(c, lut, {1000, 70, -100}, 1.0f, 0.5f), delta = 70.0f - e70;
    for (int mode = 0; mode < 2; mode++) {
      printf("  %-24s %-7s ", mode == 0 ? vars[v].name : "", mode == 0 ? "no-recal" : "recal");
      for (int i = 0; i < 6; i++) {
        float e = estimate(c, lut, {1000, lv[i], -100}, 1.0f, 0.5f) + (mode ? delta : 0.0f);
        printf("%+6.1f ", e - lv[i]);
      }
      printf("\n");
    }
  }

  // ---------------------------------------------------------------- TEST 6
  printf("\nTEST 6: AGC dynamics - 60 dB for 3 s, 95 dB for 3 s, back to 60 dB (1 kHz, 128 ms readings)\n");
  {
    MicCfg c = cfg; MicState m; Dsp d;
    micInit(&m, &c, 4242); dspInit(&d, &c);
    Scene seq[3] = {{1000, 60, -100}, {1000, 95, -100}, {1000, 60, -100}};
    float dur[3] = {3.0f, 3.0f, 8.0f};
    micSetScene(&m, &c, &seq[0]);
    runBlocks(&m, &c, &d, (int)(0.5f * FS_HZ / BLOCK)); d.sumSq = 0; d.n = 0;   // warm-up
    f = fopen("results/step.csv", "w"); fprintf(f, "t,true_dba,est_dba\n");
    float t = 0; float tRecover = -1, worstDown = 0, worstUp = 0;
    for (int s = 0; s < 3; s++) {
      micSetScene(&m, &c, &seq[s]);
      float tru = sceneTrueDba(&seq[s]); int nw = (int)(dur[s] / 0.128f);
      for (int w = 0; w < nw; w++) {
        runBlocks(&m, &c, &d, WIN_BLOCKS);
        float e = lutInterp(lut.in, lut.out, NLUT, dspTakeLevelDb(&d)); t += 0.128f;
        fprintf(f, "%.3f,%.1f,%.2f\n", t, tru, e);
        if (s == 1 && fabs(e - tru) > fabs(worstUp)) worstUp = e - tru;
        if (s == 2 && fabs(e - tru) > fabs(worstDown)) worstDown = e - tru;
        if (s == 2 && tRecover < 0 && w > 3 && fabs(e - tru) < 1.5f) tRecover = (w + 1) * 0.128f;
      }
    }
    fclose(f);
    printf("  worst reading error after step UP   (60 -> 95 dB): %+6.1f dB\n", worstUp);
    printf("  worst reading error after step DOWN (95 -> 60 dB): %+6.1f dB\n", worstDown);
    printf("  time until readings are within 1.5 dB again after the step down: %.1f s\n", tRecover);
  }
  printf("\nNotes: MAX9814 values marked ASSUMED in max9814_core.h (sensitivity, compression slope,\n"
         "capsule noise, ADC noise) are not datasheet numbers; every result depends on them.\n");
  return 0;
}
