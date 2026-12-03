#ifndef AUDIO_RING_H
#define AUDIO_RING_H

#include <stdint.h>
#include <stddef.h>

#define AUDIO_SAMPLE_RATE 48000u
#define AUDIO_BLOCK_FRAMES 256u
#define PCM_RING_FRAMES 4096u

typedef struct {
    int16_t samples[PCM_RING_FRAMES];
    volatile uint32_t read_index;
    volatile uint32_t write_index;
} pcm_ring16_t;

typedef struct {
    uint32_t packet_count;
    uint32_t short_packet_count;
    uint32_t underrun_count;
    uint32_t overrun_count;
    uint32_t frame_count;
} audio_stats_t;

void audio_ring_init(pcm_ring16_t *ring);
uint32_t audio_ring_available(const pcm_ring16_t *ring);
uint32_t audio_ring_space(const pcm_ring16_t *ring);
uint32_t audio_ring_write(pcm_ring16_t *ring, const int16_t *samples, uint32_t frames);
uint32_t audio_ring_read(pcm_ring16_t *ring, int16_t *samples, uint32_t frames);

#endif
