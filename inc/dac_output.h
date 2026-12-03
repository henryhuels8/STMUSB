#ifndef DAC_OUTPUT_H
#define DAC_OUTPUT_H

#include "audio_ring.h"

void dac_output_init(pcm_ring16_t *ring);
void dac_output_start(void);
void dac_output_timer_handler(void);
uint32_t dac_output_underrun_count(void);

#endif
