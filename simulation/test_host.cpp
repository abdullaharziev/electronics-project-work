// Host test: g++ -O2 -o test_host test_host.cpp -lm && ./test_host
#include <stdio.h>
#include "noise_core.h"

static float measure(const MicModel &mm, float hz, float toneSpl, float bandSpl, float seconds = 2.0f) {
  for (int i = 0; i < 3; i++) AW[i].z1 = AW[i].z2 = 0;
  VirtualMic mic(mm); LeqAcc acc;
  int n = (int)(FS_HZ * seconds);
  for (int i = 0; i < n; i++) {
    float y = aWeight(mic.sample(hz, toneSpl, bandSpl));
    if (i > 2000) { acc.sumSq += (double)y * y; acc.n++; }    // skip filter settling
  }
  return leqToDbA(acc, mm.sensDbfs);
}
int main() {
  printf("TEST 1: A-weighting @ 80 dB SPL tone (INMP441), expected vs measured\n");
  float f[] = {125, 250, 500, 1000, 2000, 4000};
  float e[] = {-16.1, -8.6, -3.2, 0.0, 1.2, 1.0};
  for (int i = 0; i < 6; i++) {
    float m = measure(MIC_INMP441, f[i], 80, 0);
    printf("  %5.0f Hz  expected %6.1f dBA  measured %6.1f  error %+5.2f dB\n", f[i], 80 + e[i], m, m - (80 + e[i]));
  }
  printf("\nTEST 2: level sweep, 1 kHz tone, true dBA vs reported\n");
  printf("  true |  INMP441 err |  KY-037* err\n");
  float lv[] = {30, 40, 50, 60, 70, 80, 90, 100, 110};
  for (int i = 0; i < 9; i++) {
    float a = measure(MIC_INMP441, 1000, lv[i], 0), b = measure(MIC_KY037, 1000, lv[i], 0);
    printf("  %4.0f | %+8.2f dB | %+8.2f dB\n", lv[i], a - lv[i], b - lv[i]);
  }
  printf("\n* KY-037 parameters are assumptions, see noise_core.h\n");
  return 0;
}
