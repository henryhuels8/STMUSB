#include "audio_activity.h"

void audio_activity_init(audio_activity_t *activity)
{
    activity->window_peak = 0;
    activity->window_count = 0;
    activity->last_active_ms = 0;
    activity->last_input_ms = 0;
    activity->led = 0;
    activity->current_peak = 0;
    activity->max_peak = 0;
    activity->windows_total = 0;
}

void audio_activity_feed(audio_activity_t *activity, const int16_t *samples,
                         uint32_t count, uint32_t now_ms)
{
    activity->last_input_ms = now_ms;

    for (uint32_t i = 0; i < count; ++i)
    {
        /* Widen to int32 before abs so -32768 cannot overflow */
        const int32_t value = samples[i];
        const uint32_t magnitude = (uint32_t)(value < 0 ? -value : value);

        if (magnitude > activity->window_peak)
        {
            activity->window_peak = magnitude;
        }

        if (++activity->window_count >= AUDIO_ACTIVITY_WINDOW_SAMPLES)
        {
            const uint32_t peak = activity->window_peak;
            activity->current_peak = peak;
            activity->windows_total++;
            if (peak > activity->max_peak)
            {
                activity->max_peak = peak;
            }

            if (peak >= AUDIO_ACTIVITY_ON_THRESHOLD)
            {
                activity->led = 1;
                activity->last_active_ms = now_ms;
            }
            else if (peak < AUDIO_ACTIVITY_OFF_THRESHOLD &&
                     (uint32_t)(now_ms - activity->last_active_ms) >= AUDIO_ACTIVITY_HOLD_MS)
            {
                activity->led = 0;
            }

            activity->window_peak = 0;
            activity->window_count = 0;
        }
    }
}

uint8_t audio_activity_led(const audio_activity_t *activity, uint32_t now_ms)
{
    if ((uint32_t)(now_ms - activity->last_input_ms) > AUDIO_ACTIVITY_TIMEOUT_MS)
    {
        return 0;   /* input stalled or stopped */
    }
    return activity->led;
}
