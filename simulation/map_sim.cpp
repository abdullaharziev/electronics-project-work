// map_sim.cpp - simulated DAYTIME noise map of a residential street
// 20 virtual MAX9814 nodes (50 dB gain, A/R 1:2000, 10-bit ADC) measure an invented sound field.
// Build:  g++ -O2 -o map_sim map_sim.cpp -lm
// Run:    mkdir -p results && ./map_sim > results/map_output.txt
// Writes: results/map_nodes.csv (readings) and results/map_truth.csv (true field, 1 m grid)
#include <stdio.h>
#include <stdlib.h>
#include "max9814_core.h"

static int16_t buf[BLOCK];
#define NSK 24                              // calibration table: 30..76 dB in 2 dB steps (as in the sketch)
#define RATIO 2000.0f

// ------------------------------------------------------------ street model
// Free-field assumption: no buildings, no reflections, no wind. Distances in metres.
static const float AREA_W = 160, AREA_H = 60, ROAD_Y = 30;
static const float CONS_X = 110, CONS_Y = 12;      // construction site: 85 dBA at 5 m
static const float CAFE_X = 35,  CAFE_Y = 44;      // cafe terrace:      60 dBA at 3 m
static const float TRAFFIC_REF_DBA = 62;           // traffic: 62 dBA at 10 m from the road centre line
static const float AMBIENT_DBA = 45;               // everything else

static double dbSum(double a, double b) { return 10.0 * log10(pow(10.0, a / 10.0) + pow(10.0, b / 10.0)); }

// Traffic = a row of point sources along the road (about a line source), normalised at the reference point.
static double trafficRaw(double x, double y) {
  double p = 0;
  for (double sx = -40; sx <= 200; sx += 4) {
    double d = sqrt((x - sx) * (x - sx) + (y - ROAD_Y) * (y - ROAD_Y)); if (d < 2) d = 2;
    p += pow(10.0, -2.0 * log10(d));               // -20 log10(d) in power terms
  }
  return 10.0 * log10(p);
}
static double trafficDba(double x, double y) {
  static double norm = 0; if (norm == 0) norm = TRAFFIC_REF_DBA - trafficRaw(80, ROAD_Y + 10);
  return trafficRaw(x, y) + norm;
}
static double consDba(double x, double y) {
  double d = sqrt((x - CONS_X) * (x - CONS_X) + (y - CONS_Y) * (y - CONS_Y)); if (d < 2) d = 2;
  return 85.0 - 20.0 * log10(d / 5.0);
}
static double cafeDba(double x, double y) {
  double d = sqrt((x - CAFE_X) * (x - CAFE_X) + (y - CAFE_Y) * (y - CAFE_Y)); if (d < 1) d = 1;
  return 60.0 - 20.0 * log10(d / 3.0);
}
static double noiseDba(double x, double y) {        // broadband part: traffic + cafe + ambient
  return dbSum(dbSum(trafficDba(x, y), cafeDba(x, y)), AMBIENT_DBA);
}
static double fieldDba(double x, double y) { return dbSum(noiseDba(x, y), consDba(x, y)); }

// Scene at a position: broadband part as white noise, construction as an 800 Hz tone.
static Scene sceneAt(double x, double y) {
  Scene s;
  s.toneHz = 800.0f;
  s.toneSpl = (float)(consDba(x, y) - aWeightDb(800.0f));                 // unweighted SPL of the tone
  s.bandSpl = (float)(noiseDba(x, y) - 10.0 * log10(A_WHITE_GAIN));       // unweighted SPL of the white band
  return s;
}

// ---------------------------------------------------------- node measurement
static void runBlocks(MicState *m, const MicCfg *c, Dsp *d, int nBlocks) {
  for (int i = 0; i < nBlocks; i++) {
    micFillBlock(m, c, buf, BLOCK); dspProcessBlock(d, buf, BLOCK); secureWipe(buf, BLOCK);
  }
}
static float measureLevelDb(const MicCfg &cfg, Scene sc, uint32_t seed) {
  MicCfg c = cfg; MicState m; Dsp d;
  micInit(&m, &c, seed); dspInit(&d, &c); micSetScene(&m, &c, &sc);
  runBlocks(&m, &c, &d, (int)(1.5f * FS_HZ / BLOCK)); d.sumSq = 0; d.n = 0;     // warm-up
  runBlocks(&m, &c, &d, (int)(1.0f * FS_HZ / BLOCK));                          // 1 s reading
  return dspTakeLevelDb(&d);
}

int main() {
  MicCfg nominal; cfgInit(&nominal, 50.0f, RATIO);

  // Calibration table, built once with the nominal unit (same procedure as the sketch)
  float lutIn[NSK], lutOut[NSK];
  for (int i = 0; i < NSK; i++) {
    Scene sc = {1000.0f, 30.0f + 2.0f * i, -100.0f};
    lutIn[i] = measureLevelDb(nominal, sc, 12345); lutOut[i] = sceneTrueDba(&sc);
  }

  // 20 node positions: both pavements, three back lanes north and south
  const float xs[7] = {10, 35, 60, 85, 110, 135, 155};
  float nx[20], ny[20]; int n = 0;
  for (int i = 0; i < 7; i++) { nx[n] = xs[i]; ny[n++] = 40; }          // north pavement
  for (int i = 0; i < 7; i++) { nx[n] = xs[i]; ny[n++] = 20; }          // south pavement
  const float bx[3] = {35, 85, 135};
  for (int i = 0; i < 3; i++) { nx[n] = bx[i]; ny[n++] = 55; }          // north back lane
  for (int i = 0; i < 3; i++) { nx[n] = bx[i]; ny[n++] = 5; }           // south back lane

  // Unit-to-unit variation: each node's capsule sensitivity differs (about +-1.5 dB), no per-unit calibration.
  uint32_t rs = 987654321u;
  FILE *f = fopen("results/map_nodes.csv", "w");
  fprintf(f, "node,x,y,true_dba,est_dba,status,sens_offset_db\n");
  printf("Simulated daytime street map: residential street, 20 nodes (50 dB gain, A/R 1:2000, 10-bit ADC)\n");
  printf("Sources: traffic %.0f dBA at 10 m, construction site 85 dBA at 5 m, cafe 60 dBA at 3 m, ambient %.0f dBA\n\n",
         TRAFFIC_REF_DBA, AMBIENT_DBA);
  printf(" node    x    y | true dBA | sens off | estimate | error | status\n");
  int nValid = 0, nHigh = 0, nLow = 0; double se = 0, maxAbs = 0, sum = 0;
  for (int i = 0; i < n; i++) {
    rs = rs * 1664525u + 1013904223u; float u1 = (rs >> 8) / 16777216.0f;
    rs = rs * 1664525u + 1013904223u; float u2 = (rs >> 8) / 16777216.0f;
    float off = 1.5f * sqrt(-2.0f * log(u1 + 1e-7f)) * cos(6.2831853f * u2);   // normal, std 1.5 dB
    MicCfg c = nominal; c.sensDbvPa += off;
    Scene sc = sceneAt(nx[i], ny[i]);
    float tru = sceneTrueDba(&sc);
    float est = lutInterp(lutIn, lutOut, NSK, measureLevelDb(c, sc, 5000 + i));
    uint8_t st = levelStatus(est);
    const char *sname = st == 0 ? "OK" : st == 2 ? "HIGH" : "LOW";
    char estTxt[16], errTxt[16];
    if (st == 2) snprintf(estTxt, 16, ">74"); else if (st == 1) snprintf(estTxt, 16, "<35"); else snprintf(estTxt, 16, "%.1f", est);
    if (st == 0) snprintf(errTxt, 16, "%+.1f", est - tru); else snprintf(errTxt, 16, "-");
    printf(" %3d  %4.0f %4.0f | %7.1f  | %+6.1f   | %8s | %5s | %s\n", i + 1, nx[i], ny[i], tru, off, estTxt, errTxt, sname);
    fprintf(f, "%d,%.0f,%.0f,%.2f,%.2f,%s,%.2f\n", i + 1, nx[i], ny[i], tru, est, sname, off);
    if (st == 0) { nValid++; double e = est - tru; se += e * e; sum += e; if (fabs(e) > maxAbs) maxAbs = fabs(e); }
    else if (st == 2) nHigh++; else nLow++;
  }
  fclose(f);
  printf("\nValid nodes: %d, flagged too loud (>74 dBA): %d, below floor: %d\n", nValid, nHigh, nLow);
  if (nValid) printf("Valid-node error: mean %+.2f dB, RMSE %.2f dB, worst %.2f dB\n", sum / nValid, sqrt(se / nValid), maxAbs);

  // True field on a 1 m grid for plotting and map-error calculation
  f = fopen("results/map_truth.csv", "w");
  fprintf(f, "x,y,true_dba\n");
  for (int y = 0; y <= (int)AREA_H; y++)
    for (int x = 0; x <= (int)AREA_W; x++) fprintf(f, "%d,%d,%.2f\n", x, y, fieldDba(x, y));
  fclose(f);
  return 0;
}
