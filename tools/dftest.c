// Speed and delay check for libdf (DeepFilterNet 3) at 48 kHz.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
typedef struct DFState DFState;
DFState *df_create(const char *path, float atten_lim);
size_t df_get_frame_length(DFState *);
void df_set_atten_lim(DFState *, float);
float df_process_frame(DFState *, float *in, float *out);
void df_free(DFState *);
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int main(int argc, char **argv) {
  DFState *st = df_create(argv[1], 100.0f);
  size_t hop = df_get_frame_length(st);
  const int secs = 10, n = 48000 * secs, frames = n / (int)hop;
  float *in = calloc(n, sizeof(float)), *out = calloc(n, sizeof(float));
  srand(1);
  // speech-like test: 200 Hz harmonic tone bursts in noise; a click at 5 s for the delay
  for (int i = 0; i < n; i++) {
    float t = i / 48000.0f, s = 0;
    if (fmodf(t, 1.0f) < 0.6f) for (int h = 1; h < 15; h++) s += 0.05f / h * sinf(2 * M_PI * 200 * h * t);
    in[i] = s + 0.01f * ((rand() / (float)RAND_MAX) * 2 - 1);
  }
  df_set_atten_lim(st, 100.0f);
  double worst = 0, t0 = now();
  for (int f = 0; f < frames; f++) {
    double a = now();
    df_process_frame(st, in + f * hop, out + f * hop);
    double d = now() - a; if (d > worst) worst = d;
  }
  double el = now() - t0;
  printf("hop %zu samples; %d s of audio in %.2f s: real-time factor %.2f; worst frame %.2f ms (budget %.1f ms)\n",
         hop, secs, el, el / secs, worst * 1000, hop / 48.0);
  // delay: a fresh state, silence + one loud tone burst onset; cross-correlate in vs out
  df_free(st); st = df_create(argv[1], 100.0f);
  for (int i = 0; i < n; i++) in[i] = 0.001f * ((rand() / (float)RAND_MAX) * 2 - 1);
  for (int i = 0; i < 4800; i++) { float t = i / 48000.0f; float s = 0; for (int h = 1; h < 15; h++) s += 0.1f / h * sinf(2 * M_PI * 180 * h * t); in[240000 + i] += s; }
  for (int f = 0; f < frames; f++) df_process_frame(st, in + f * hop, out + f * hop);
  int best = 0; double bv = -1;
  for (int lag = 0; lag < 9600; lag++) { double c = 0; for (int i = 236000; i < 250000; i++) c += in[i] * out[i + lag]; if (c > bv) { bv = c; best = lag; } }
  printf("delay: %d samples (%.2f ms)\n", best, best / 48.0);
  return 0;
}
