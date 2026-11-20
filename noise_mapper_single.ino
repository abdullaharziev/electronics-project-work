// noise_mapper_single.ino  -  ONE file, paste it straight into Wokwi (Arduino Uno).
// Virtual INMP441 microphone -> A-weighting -> Leq -> LEDs. No extra files needed.
// Circuit: green LED pin 4, yellow pin 3, red pin 2 (each with a resistor to GND).

#include <math.h>
#include <stdint.h>

// ---- settings you may change -------------------------------------------------
#define USE_KY037 0                 // 0 = virtual INMP441, 1 = weak KY-037-like mic
const int GREEN = 4, YELLOW = 3, RED = 2;
const float QUIET_DBA = 45, LOUD_DBA = 70, HYST = 2;
const int WINDOW = 2000;            // samples per reading (2000 @16 kHz = 0.125 s)
// ------------------------------------------------------------------------------

#define FS_HZ 16000.0f
struct Biquad { float b0, b1, b2, a1, a2, z1, z2; };
// A-weighting, 3 biquads at 16 kHz, 0 dB at 1 kHz
Biquad AW[3] = {
  {0.529092774f,  1.058185549f, 0.529092774f,  0.821563818f, 0.168741777f, 0, 0},
  {1.0f, -2.0f, 1.0f, -1.705509634f, 0.715987575f, 0, 0},
  {1.0f, -2.0f, 1.0f, -1.983886757f, 0.983951666f, 0, 0}};

float aWeight(float x) {
  for (byte i = 0; i < 3; i++) {
    Biquad &s = AW[i];
    float y = s.b0 * x + s.z1;
    s.z1 = s.b1 * x - s.a1 * y + s.z2;
    s.z2 = s.b2 * x - s.a2 * y;
    x = y;
  }
  return x;
}

// ---- virtual microphone (values per mic) -------------------------------------
#if USE_KY037
const char  MICNAME[] = "KY-037 (assumed)";
const float SENS = -20, NOISE_DBA = 50, CLIP_SPL = 100, GAIN_ERR = 4, ADC_LSB = 1;
const int   BITS = 10;
#else
const char  MICNAME[] = "INMP441";
const float SENS = -26, NOISE_DBA = 33, CLIP_SPL = 120, GAIN_ERR = 0, ADC_LSB = 0;
const int   BITS = 24;
#endif
const float A_WHITE_GAIN = 0.7483f;

uint32_t rngState = 2463534242UL;
float uni() {                                   // 0..1
  rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
  return (rngState >> 16) * (1.0f / 65536.0f);
}
float gauss() {                                 // sum of 4 uniforms ~ normal, std = 1
  return (uni() + uni() + uni() + uni() - 2.0f) * 1.7320508f;
}

// ---- scenes: tone Hz, tone dB SPL, background dB SPL, number of readings -----
struct Scene { float hz, tone, band; int reps; };
const Scene SCENES[] = {{200, 30, 35, 16}, {500, 55, 45, 16}, {1000, 72, 60, 16}, {800, 90, 75, 16}};
const byte NSCENES = 4;

int zone = 0;
void setZone(int z) {
  zone = z;
  digitalWrite(GREEN, z == 0); digitalWrite(YELLOW, z == 1); digitalWrite(RED, z == 2);
}

// one reading = WINDOW samples; no audio buffer exists at all (privacy by design)
float measure(float hz, float toneSpl, float bandSpl) {
  for (byte i = 0; i < 3; i++) AW[i].z1 = AW[i].z2 = 0;
  float one  = pow(10.0f, SENS / 20.0f);                       // FS amplitude @94 dB
  float aTone = one * pow(10.0f, (toneSpl + GAIN_ERR - 94.0f) / 20.0f);
  float rBand = one * 0.7071f * pow(10.0f, (bandSpl + GAIN_ERR - 94.0f) / 20.0f);
  float rNoise = one * 0.7071f * pow(10.0f, (NOISE_DBA - 94.0f) / 20.0f) / sqrt(A_WHITE_GAIN);
  float rTot = sqrt(rBand * rBand + rNoise * rNoise);          // merge both noises
  float clipAmp = one * pow(10.0f, (CLIP_SPL - 94.0f) / 20.0f); if (clipAmp > 1) clipAmp = 1;
  float q = (BITS >= 24) ? 0 : (float)((long)1 << (BITS - 1));

  float w = 6.2831853f * hz / FS_HZ, cw = cos(w), sw = sin(w);
  float c = 1, s = 0;                                          // rotating phasor = sine
  float sumSq = 0;
  for (int n = 0; n < WINDOW; n++) {
    float x = aTone * s + rTot * gauss();                      // virtual mic sample
    if (x > clipAmp) x = clipAmp; if (x < -clipAmp) x = -clipAmp;
    if (q > 0) { x += ADC_LSB * gauss() / q; x = floor(x * q + 0.5f) / q; }
    float y = aWeight(x);
    if (n > 300) sumSq += y * y;                               // skip filter settling
    float c2 = c * cw - s * sw; s = s * cw + c * sw; c = c2;   // advance sine
  }
  float ms = sumSq / (WINDOW - 301) + 1e-20f;
  float ms94 = one * one * 0.5f;
  return 94.0f + 10.0f * log10(ms / ms94);
}

void setup() {
  Serial.begin(115200);
  pinMode(GREEN, OUTPUT); pinMode(YELLOW, OUTPUT); pinMode(RED, OUTPUT);
  Serial.print(F("Virtual mic: ")); Serial.println(MICNAME);
  Serial.println(F("reading, dBA, zone"));
}

void loop() {
  static int count = 0;
  for (byte s = 0; s < NSCENES; s++) {
    for (int r = 0; r < SCENES[s].reps; r++) {
      float dba = measure(SCENES[s].hz, SCENES[s].tone, SCENES[s].band);
      int z;
      if (dba > LOUD_DBA + (zone >= 2 ? -HYST : HYST)) z = 2;
      else if (dba > QUIET_DBA + (zone >= 1 ? -HYST : HYST)) z = 1;
      else z = 0;
      setZone(z);
      Serial.print(++count); Serial.print(F(", ")); Serial.print(dba, 1);
      Serial.print(F(", ")); Serial.println(z == 0 ? "QUIET" : z == 1 ? "MODERATE" : "LOUD");
    }
  }
}
