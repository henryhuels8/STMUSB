#include "audio_ring.h"

void audio_ring_init(pcm_ring16_t *ring)
{
    ring->read_index = 0;
    ring->write_index = 0;
}

uint32_t audio_ring_available(const pcm_ring16_t *ring)
{
    return (ring->write_index - ring->read_index) & (PCM_RING_FRAMES - 1u);
}

uint32_t audio_ring_space(const pcm_ring16_t *ring)
{
    return PCM_RING_FRAMES - 1u - audio_ring_available(ring);
}

uint32_t audio_ring_write(pcm_ring16_t *ring, const int16_t *samples, uint32_t frames)
{
    uint32_t space = audio_ring_space(ring);
    if (frames > space)
    {
        frames = space;
    }

    for (uint32_t i = 0; i < frames; ++i)
    {
        ring->samples[ring->write_index] = samples[i];
        ring->write_index = (ring->write_index + 1u) & (PCM_RING_FRAMES - 1u);
    }

    return frames;
}

uint32_t audio_ring_read(pcm_ring16_t *ring, int16_t *samples, uint32_t frames)
{
    uint32_t available = audio_ring_available(ring);
    if (frames > available)
    {
        frames = available;
    }

    for (uint32_t i = 0; i < frames; ++i)
    {
        samples[i] = ring->samples[ring->read_index];
        ring->read_index = (ring->read_index + 1u) & (PCM_RING_FRAMES - 1u);
    }

    return frames;
}
