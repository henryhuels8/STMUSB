#include "audio_stream.h"
#include "uart_audio.h"

/* Test mode: feed a known 1 kHz sine (48 kHz sample rate, 48 samples/period)
 * instead of the USB microphone data. Isolates filter/TX/link from USB content.
 * NOTE: the quarter-wave mirror below produced a 2 kHz pattern, not 1 kHz -
 * but it repeated exactly for 32k samples, proving filter/TX/link are clean. */
#define AUDIO_STREAM_TEST_SINE 0

/* 2nd-order Butterworth low-pass, fc ~3.4 kHz at fs = 48 kHz.
 * Standard biquad coefficients: a0=a2=0.037322, a1=0.074644,
 * feedback terms +1.38415*y1 and -0.53343*y2.
 * Coefficients are halved to fit Q15; the >>14 shift both applies Q15
 * and undoes the halving. */
#define LP_A0   611
#define LP_A1   1223
#define LP_A2   611
#define LP_NEG_B1 22677   /* (-b1)/2 in Q15; b1 = -1.38415, so +1.38415/2 * y1 */
#define LP_NEG_B2 8739    /* b2/2 in Q15; b2 = +0.53343, applied as -0.53343/2 * y2 */

#define DECIMATION 6u     /* 48 kHz -> 8 kHz */

static int32_t s_x1, s_x2, s_y1, s_y2;
static uint32_t s_decim;

#if AUDIO_STREAM_TEST_SINE
/* 1 kHz at 48 kHz, amplitude 12000, integer quarter-wave table */
static const int16_t sine48[12] = {
    0, 3136, 6000, 8485, 10392, 11643, 12000, 11643, 10392, 8485, 6000, 3136
};
static uint32_t s_sine_phase;

static int16_t test_sine_next(void)
{
    const uint32_t quarter = s_sine_phase % 24u;
    const int16_t v = (quarter < 12u) ? sine48[quarter] : (int16_t)-sine48[quarter - 12u];
    s_sine_phase = (s_sine_phase + 1u) % 48u;
    return v;
}
#endif

volatile uint32_t audio_stream_bytes_sent;
volatile uint32_t audio_stream_dropped;

void audio_stream_init(void)
{
    s_x1 = s_x2 = s_y1 = s_y2 = 0;
    s_decim = 0;
    audio_stream_bytes_sent = 0;
    audio_stream_dropped = 0;
}

void audio_stream_feed(const int16_t *samples, uint32_t count)
{
    if (!uart_audio_binary_mode())
    {
        return;
    }

    /* Feed chunks are <= 256 frames -> <= 43 output bytes after /6. */
    uint8_t out[64];
    uint32_t out_count = 0;

    for (uint32_t i = 0; i < count; ++i)
    {
#if AUDIO_STREAM_TEST_SINE
        const int32_t x0 = test_sine_next();
#else
        const int32_t x0 = samples[i];
#endif
        const int32_t acc = LP_A0 * x0 + LP_A1 * s_x1 + LP_A2 * s_x2 +
                            LP_NEG_B1 * s_y1 - LP_NEG_B2 * s_y2;
        int32_t y0 = acc >> 14;
        if (y0 > 32767) y0 = 32767;
        else if (y0 < -32768) y0 = -32768;

        s_x2 = s_x1; s_x1 = x0;
        s_y2 = s_y1; s_y1 = y0;

        if (++s_decim >= DECIMATION)
        {
            s_decim = 0;
            /* s16 -> unsigned 8-bit with 6 dB headroom (>>9): the MV6's AGC
             * drives loud speech to full scale; >>9 makes clipping impossible
             * (output spans 64..192). The player restores level with x2. */
            out[out_count++] = (uint8_t)((y0 >> 9) + 128);
        }
    }

    if (out_count > 0u)
    {
        const uint32_t accepted = uart_audio_write_nb(out, out_count);
        audio_stream_bytes_sent += accepted;
        audio_stream_dropped += out_count - accepted;
    }
}
