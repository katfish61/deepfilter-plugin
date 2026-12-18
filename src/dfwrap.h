// C interface to DeepFilterNet 3 (rust/dfwrap). Mono, 48 kHz, frames of dfw_frame_length() samples.
#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Dfw Dfw;
Dfw *dfw_create(float atten_lim_db);        // NULL on failure
size_t dfw_frame_length(const Dfw *st);
void dfw_set_atten_lim(Dfw *st, float lim_db);
int dfw_process(Dfw *st, const float *input, float *output);  // 0 = ok
void dfw_free(Dfw *st);
#ifdef __cplusplus
}
#endif
