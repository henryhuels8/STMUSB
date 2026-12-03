#ifndef AUDIO_STREAM_H
#define AUDIO_STREAM_H

#include <stdint.h>
#include <stdbool.h>

/* Optional binary audio streaming over the UART bridge.
 *
 * Takes the already-decoded 48 kHz mono s16 PCM, applies a 2nd-order
 * Butterworth low-pass (fc ~= 3.4 kHz anti-aliasing), decimates by 6 to
 * 8 kHz, and converts to unsigned 8-bit PCM (0x80 midpoint, WAV-compatible).
 * 8000 bytes/s fits in the 115200 baud link (~70% utilization).
 *
 * Streaming only runs while binary mode is enabled, which is toggled by the
 * host sending 'S' (start) / 'Q' (stop) over the UART RX line. While binary
 * mode is on, all text/printf output is suppressed so it cannot corrupt the
 * audio byte stream. */

extern volatile uint32_t audio_stream_bytes_sent;
extern volatile uint32_t audio_stream_dropped;

void audio_stream_init(void);

/* Feed 48 kHz mono s16. Cheap (biquad + decimate); safe to call from the
 * main-loop USB capture task. No-op unless binary mode is enabled. */
void audio_stream_feed(const int16_t *samples, uint32_t count);

#endif
