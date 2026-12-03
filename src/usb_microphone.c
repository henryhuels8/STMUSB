#include "usb_microphone.h"
#include "usb_debug.h"
#include "audio_stream.h"
#include "stm32h7xx_hal.h"
#include "tusb.h"
#include <string.h>

static pcm_ring16_t *mic_ring;
static audio_activity_t *mic_activity;
static uint8_t audio_idx = TUSB_INDEX_INVALID_8;
static uint8_t capture_stream_idx = TUSB_INDEX_INVALID_8;
static tuh_audio_stream_config_t capture_config;
static bool mic_streaming;
static usb_mic_state_t mic_state = USB_MIC_STATE_DISCONNECTED;
static uint32_t packet_count;
static uint32_t mount_count;
static uint32_t short_packet_count;

void usb_microphone_init(pcm_ring16_t *ring, audio_activity_t *activity)
{
    mic_ring = ring;
    mic_activity = activity;
    audio_idx = TUSB_INDEX_INVALID_8;
    capture_stream_idx = TUSB_INDEX_INVALID_8;
    mic_streaming = false;
    mic_state = USB_MIC_STATE_DISCONNECTED;
}

usb_mic_state_t usb_microphone_state(void)
{
    return mic_state;
}

bool usb_microphone_is_streaming(void)
{
    return mic_streaming;
}

uint32_t usb_microphone_packet_count(void)
{
    return packet_count;
}

uint32_t usb_microphone_mount_count(void)
{
    return mount_count;
}

void tuh_audio_capture_cb(uint8_t idx, uint8_t stream_idx, uint16_t xferred_bytes)
{
    (void)idx;
    (void)stream_idx;
    packet_count++;
    usb_debug.packet_count++;
    usb_debug.byte_count += xferred_bytes;
    usb_debug.last_packet_bytes = xferred_bytes;
    usb_debug.last_packet_ms = HAL_GetTick();
    if (xferred_bytes < 16u)
    {
        short_packet_count++;
        usb_debug.short_packet_count++;
    }
}

void tuh_audio_event_cb(uint8_t idx, uint8_t stream_idx, tuh_audio_event_t event,
                        tusb_xfer_result_t result)
{
    (void)idx;
    (void)stream_idx;

    if (event == TUH_AUDIO_EVENT_START_COMPLETE)
    {
        mic_streaming = (result == XFER_RESULT_SUCCESS);
        if (mic_streaming)
        {
            usb_debug.start_complete_ok++;
            usb_debug_set_stage(USB_STAGE_STREAMING);
        }
        else
        {
            usb_debug.start_complete_fail++;
        }
        mic_state = mic_streaming ? USB_MIC_STATE_STREAMING : USB_MIC_STATE_MOUNTED;
        return;
    }

    if (event == TUH_AUDIO_EVENT_XFER_FAILED)
    {
        usb_debug.xfer_fail_count++;
    }

    mic_streaming = false;
    mic_state = USB_MIC_STATE_MOUNTED;
}

/* Generic enumeration events (weak overrides of TinyUSB host callbacks) */
void tuh_mount_cb(uint8_t daddr)
{
    usb_debug.mount_count++;
    usb_debug.mounted_daddr = daddr;
    usb_debug_set_stage(USB_STAGE_DEVICE_MOUNTED);
}

void tuh_umount_cb(uint8_t daddr)
{
    (void)daddr;
    usb_debug.umount_count++;
    usb_debug.mounted_daddr = 0;
    usb_debug_set_stage(USB_STAGE_HOST_LOOP);
}

void tuh_audio_mount_cb(uint8_t idx)
{
    mount_count++;
    mic_state = USB_MIC_STATE_MOUNTED;
    usb_debug.audio_mount_count++;
    usb_debug_set_stage(USB_STAGE_AUDIO_MOUNTED);

    uint8_t stream_total = tuh_audio_stream_count(idx);
    usb_debug.audio_stream_count = stream_total;

    for (uint8_t stream_idx = 0; stream_idx < stream_total; ++stream_idx)
    {
        if (!tuh_audio_stream_exists(idx, stream_idx))
        {
            continue;
        }
        if (tuh_audio_stream_direction(idx, stream_idx) != TUH_AUDIO_STREAM_CAPTURE)
        {
            continue;
        }

        usb_debug.audio_capture_streams++;
        uint8_t cfg_count = tuh_audio_config_count(idx, stream_idx);
        usb_debug.audio_config_count = cfg_count;

        for (uint8_t i = 0; i < cfg_count; ++i)
        {
            tuh_audio_stream_config_t config;
            if (!tuh_audio_config_get(idx, stream_idx, i, &config))
            {
                continue;
            }

            /* Record the first two advertised configs for SWD inspection */
            if (i == 0u)
            {
                usb_debug.cfg0_rate = config.sample_rate;
                usb_debug.cfg0_format = (uint32_t)config.format;
                usb_debug.cfg0_channels = config.channels;
            }
            if (i == 1u)
            {
                usb_debug.cfg1_rate = config.sample_rate;
                usb_debug.cfg1_format = (uint32_t)config.format;
                usb_debug.cfg1_channels = config.channels;
            }

            /* Accept 16-bit PCM, or 24-bit PCM in 32-bit slots (Shure MV6/MV88) */
            if ((config.format != TUH_AUDIO_FORMAT_S16_LE &&
                 config.format != TUH_AUDIO_FORMAT_S24_LE) ||
                config.sample_rate != AUDIO_SAMPLE_RATE)
            {
                continue;
            }

            uint8_t config_channels = config.channels;
            if (config_channels < 1u || config_channels > 2u)
            {
                continue;
            }

            usb_debug.configure_attempts++;
            if (!tuh_audio_configure(idx, stream_idx, i))
            {
                continue;
            }
            usb_debug.configure_ok++;

            audio_idx = idx;
            capture_stream_idx = stream_idx;
            capture_config = config;
            mic_streaming = tuh_audio_start(idx, stream_idx);
            if (mic_streaming)
            {
                usb_debug.start_submitted++;
            }
            usb_debug_set_stage(USB_STAGE_STREAM_CONFIGURED);
            return;
        }
    }
}

void tuh_audio_umount_cb(uint8_t idx)
{
    if (idx == audio_idx)
    {
        mic_streaming = false;
        mic_state = USB_MIC_STATE_DISCONNECTED;
        audio_idx = TUSB_INDEX_INVALID_8;
        capture_stream_idx = TUSB_INDEX_INVALID_8;
        usb_debug_set_stage(USB_STAGE_DEVICE_MOUNTED);
    }
}

void usb_microphone_task(void)
{
    if (!mic_streaming || audio_idx == TUSB_INDEX_INVALID_8 ||
        capture_stream_idx == TUSB_INDEX_INVALID_8)
    {
        return;
    }

    uint32_t available = tuh_audio_read_available(audio_idx, capture_stream_idx);
    if (available == 0u)
    {
        return;
    }

    const bool is_s24 = (capture_config.format == TUH_AUDIO_FORMAT_S24_LE);
    const uint32_t channels = capture_config.channels;
    const uint32_t frame_bytes = (is_s24 ? 4u : 2u) * channels;

    uint8_t raw[1024];
    const uint32_t read_limit = (uint32_t)sizeof(raw) / frame_bytes;
    if (available > read_limit)
    {
        available = read_limit;
    }

    uint32_t frames = tuh_audio_read(audio_idx, capture_stream_idx, raw, available);
    if (frames == 0u)
    {
        return;
    }
    if (frames > 256u)
    {
        frames = 256u;
    }

    /* Decode to mono s16. S24_LE keeps the top 16 bits of each 32-bit slot. */
    int16_t mono[256];
    for (uint32_t i = 0; i < frames; ++i)
    {
        const uint8_t *frame = &raw[i * frame_bytes];
        int32_t value;
        if (is_s24)
        {
            value = ((int32_t)tu_le32toh(tu_unaligned_read32(frame))) >> 8;
            if (channels == 2u)
            {
                const int32_t right = ((int32_t)tu_le32toh(tu_unaligned_read32(frame + 4u))) >> 8;
                value = (value + right) / 2;
            }
        }
        else
        {
            value = (int16_t)tu_le16toh(tu_unaligned_read16(frame));
            if (channels == 2u)
            {
                const int32_t right = (int16_t)tu_le16toh(tu_unaligned_read16(frame + 2u));
                value = (value + right) / 2;
            }
        }
        mono[i] = (int16_t)value;
    }

    audio_ring_write(mic_ring, mono, frames);

    /* On-device discontinuity check: count big sample-to-sample jumps */
    static int16_t prev_sample;
    for (uint32_t i = 0; i < frames; ++i)
    {
        const int32_t d = (int32_t)mono[i] - prev_sample;
        if (d > 8000 || d < -8000)
        {
            usb_debug.mic_jump_count++;
        }
        prev_sample = mono[i];
    }

    audio_activity_feed(mic_activity, mono, frames, HAL_GetTick());
    audio_stream_feed(mono, frames);
}
