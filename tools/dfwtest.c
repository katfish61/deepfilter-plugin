// Speed and delay check for libdf (DeepFilterNet 3) at 48 kHz.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
typedef struct Dfw Dfw;
Dfw *dfw_create(float, unsigned);
size_t dfw_frame_length(const Dfw *);
void dfw_set_atten_lim(Dfw *, float);
int dfw_process(Dfw *, const float *, float *);
void dfw_free(Dfw *);
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int main(int argc, char **argv) {
  Dfw *st = dfw_create(100.0f, 48000);
  size_t hop = dfw_frame_length(st);
  const int secs = 10, n = 48000 * secs, frames = n / (int)hop;
  float *in = calloc(n, sizeof(float)), *out = calloc(n, sizeof(float));
  srand(1);
  // speech-like test: 200 Hz harmonic tone bursts in noise; a click at 5 s for the delay
  for (int i = 0; i < n; i++) {
    float t = i / 48000.0f, s = 0;
    if (fmodf(t, 1.0f) < 0.6f) for (int h = 1; h < 15; h++) s += 0.05f / h * sinf(2 * M_PI * 200 * h * t);
    in[i] = s + 0.01f * ((rand() / (float)RAND_MAX) * 2 - 1);
  }
  dfw_set_atten_lim(st, 100.0f);
  double worst = 0, t0 = now();
  for (int f = 0; f < frames; f++) {
    double a = now();
    dfw_process(st, in + f * hop, out + f * hop);
    double d = now() - a; if (d > worst) worst = d;
  }
  double el = now() - t0;
  printf("hop %zu samples; %d s of audio in %.2f s: real-time factor %.2f; worst frame %.2f ms (budget %.1f ms)\n",
         hop, secs, el, el / secs, worst * 1000, hop / 48.0);
  // delay: a fresh state, silence + one loud tone burst onset; cross-correlate in vs out
  dfw_free(st); st = dfw_create(100.0f, 48000);
  for (int i = 0; i < n; i++) in[i] = 0.001f * ((rand() / (float)RAND_MAX) * 2 - 1);
  for (int i = 0; i < 4800; i++) { float t = i / 48000.0f; float s = 0; for (int h = 1; h < 15; h++) s += 0.1f / h * sinf(2 * M_PI * 180 * h * t); in[240000 + i] += s; }
  for (int f = 0; f < frames; f++) dfw_process(st, in + f * hop, out + f * hop);
  int best = 0; double bv = -1;
  for (int lag = 0; lag < 9600; lag++) { double c = 0; for (int i = 236000; i < 250000; i++) c += in[i] * out[i + lag]; if (c > bv) { bv = c; best = lag; } }
  printf("delay: %d samples (%.2f ms)\n", best, best / 48.0);
  return 0;
}
