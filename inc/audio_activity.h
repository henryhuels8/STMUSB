#ifndef AUDIO_ACTIVITY_H
#define AUDIO_ACTIVITY_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Window ~10 ms of 48 kHz audio. Thresholds measured on the Shure MV6:
 * quiet-room floor peaks ~400-1400, speech/clap peaks ~20000-32700.
 * ON/OFF sit between the bands with hysteresis; 100 ms hold keeps claps visible. */
#define AUDIO_ACTIVITY_WINDOW_SAMPLES 480u
#define AUDIO_ACTIVITY_ON_THRESHOLD   3000u  /* ~0.09 full scale */
#define AUDIO_ACTIVITY_OFF_THRESHOLD  1800u  /* ~0.05 full scale */
#define AUDIO_ACTIVITY_HOLD_MS        100u
#define AUDIO_ACTIVITY_TIMEOUT_MS     300u   /* no samples -> LED off */

typedef struct {
    uint32_t window_peak;
    uint32_t window_count;
    uint32_t last_active_ms;
    uint32_t last_input_ms;
    uint8_t  led;

    /* Debugger-visible diagnostics */
    volatile uint32_t current_peak;      /* peak of the last completed window */
    volatile uint32_t max_peak;          /* largest window peak ever seen     */
    volatile uint32_t windows_total;     /* completed amplitude windows       */
} audio_activity_t;

void audio_activity_init(audio_activity_t *activity);

/* Feed decoded mono s16 samples. Handles arbitrary chunk sizes. Safe to call
 * from the main loop; cheap (max over a window). */
void audio_activity_feed(audio_activity_t *activity, const int16_t *samples,
                         uint32_t count, uint32_t now_ms);

/* Current LED decision. Returns 0 if the input has gone stale. */
uint8_t audio_activity_led(const audio_activity_t *activity, uint32_t now_ms);

#endif
