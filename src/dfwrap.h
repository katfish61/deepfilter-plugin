// C interface to DeepFilterNet 3 (rust/dfwrap). Mono, at the host's rate (resampled to 48 kHz inside),
// frames of dfw_frame_length() samples (10 ms).
#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Dfw Dfw;
Dfw *dfw_create(float atten_lim_db, unsigned sample_rate);  // NULL on failure or an unsupported rate
size_t dfw_frame_length(const Dfw *st);
size_t dfw_delay(const Dfw *st);  // input to output, in samples at the host rate
void dfw_set_atten_lim(Dfw *st, float lim_db);
int dfw_process(Dfw *st, const float *input, float *output);  // 0 = ok
void dfw_free(Dfw *st);
#ifdef __cplusplus
}
#endif
