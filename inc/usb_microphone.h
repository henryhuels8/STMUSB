#ifndef USB_MICROPHONE_H
#define USB_MICROPHONE_H

#include <stdbool.h>
#include <stdint.h>
#include "audio_ring.h"
#include "audio_activity.h"

typedef enum {
    USB_MIC_STATE_DISCONNECTED = 0,
    USB_MIC_STATE_MOUNTED,
    USB_MIC_STATE_STREAMING
} usb_mic_state_t;

void usb_microphone_init(pcm_ring16_t *ring, audio_activity_t *activity);
void usb_microphone_task(void);
bool usb_microphone_is_streaming(void);
usb_mic_state_t usb_microphone_state(void);
uint32_t usb_microphone_packet_count(void);
uint32_t usb_microphone_mount_count(void);

#endif
