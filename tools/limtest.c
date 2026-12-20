#include <stdio.h>
#include <stdlib.h>
#include <math.h>
typedef struct Dfw Dfw;
Dfw *dfw_create(float, unsigned); size_t dfw_frame_length(const Dfw *); void dfw_set_atten_lim(Dfw *, float);
int dfw_process(Dfw *, const float *, float *); void dfw_free(Dfw *);
int main(void) {
  const int n = 48000 * 3; float *in = malloc(n * 4), *out = malloc(n * 4); srand(3);
  for (int i = 0; i < n; i++) in[i] = 0.02f * ((rand() / (float)RAND_MAX) * 2 - 1);
  float lims[] = { 6, 18, 40, 100 };
  for (int k = 0; k < 4; k++) {
    for (int mode = 0; mode < 2; mode++) {
      Dfw *st = mode ? dfw_create(100, 48000) : dfw_create(lims[k], 48000);
      if (mode) dfw_set_atten_lim(st, lims[k]);
      int hop = dfw_frame_length(st);
      for (int f = 0; f < n / hop; f++) dfw_process(st, in + f * hop, out + f * hop);
      double a = 0, b = 0; for (int i = 48000; i < n; i++) { a += in[i] * in[i]; b += out[i] * out[i]; }
      printf("limit %3.0f dB (%s): noise reduced by %.1f dB\n", lims[k], mode ? "set later" : "at create", 10 * log10(a / (b + 1e-20)));
      dfw_free(st);
    }
  }
}
