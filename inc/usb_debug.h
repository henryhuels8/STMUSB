#ifndef USB_DEBUG_H
#define USB_DEBUG_H

#include <stdint.h>

/* USB host bring-up stages. Watch usb_debug.stage over SWD to see how far
 * initialization/enumeration gets. */
typedef enum {
    USB_STAGE_BOOT              = 0,    /* entered main()                            */
    USB_STAGE_CLOCKS_OK         = 1,    /* clocks + LED + USB GPIO initialized       */
    USB_STAGE_TUSB_INIT_OK      = 2,    /* tusb_init() returned true                 */
    USB_STAGE_HOST_LOOP         = 3,    /* tuh_task() is being serviced              */
    USB_STAGE_PORT_CONNECT      = 4,    /* HPRT.PCSTS set: device is driving the bus */
    USB_STAGE_DEVICE_MOUNTED    = 5,    /* enumeration + SET_CONFIGURATION complete  */
    USB_STAGE_AUDIO_MOUNTED     = 6,    /* UAC function parsed by audio class driver */
    USB_STAGE_STREAM_CONFIGURED = 7,    /* alt setting + sample rate configured      */
    USB_STAGE_STREAMING         = 8,    /* isochronous IN capture running            */
    USB_STAGE_TUSB_INIT_FAILED  = 0xFEu
} usb_debug_stage_t;

typedef struct {
    /* Stage machine */
    volatile uint32_t stage;              /* usb_debug_stage_t                       */
    volatile uint32_t heartbeat;          /* increments every 100 ms main-loop tick  */

    /* Low-level liveness */
    volatile uint32_t irq_count;          /* OTG_HS_IRQHandler entries               */
    volatile uint32_t tuh_task_count;     /* tuh_task() calls                        */

    /* USB1_OTG_HS register snapshot, refreshed every 100 ms from the main loop.
     * Key bits:
     *   reg_gintsts bit1  CMOD    : 1 = host mode active
     *   reg_gccfg   bit16 PWRDWN  : 1 = embedded FS PHY powered up
     *   reg_gahbcfg bit0  GINT    : 1 = global interrupt enable
     *   reg_gusbcfg bit30 FHMOD   : 1 = forced host mode
     *   reg_hprt    bit12 PPWR    : 1 = host port power requested (register only)
     *   reg_hprt    bit0  PCSTS   : 1 = device connected (D+/D- pull-up seen)
     *   reg_hfnum   [15:0]        : frame number, advances when SOFs are sent
     */
    volatile uint32_t reg_gotgctl;        /* 0x000 */
    volatile uint32_t reg_gahbcfg;        /* 0x008 */
    volatile uint32_t reg_gusbcfg;        /* 0x00C */
    volatile uint32_t reg_grstctl;        /* 0x010 */
    volatile uint32_t reg_gintsts;        /* 0x014 */
    volatile uint32_t reg_gintmsk;        /* 0x018 */
    volatile uint32_t reg_gccfg;          /* 0x038 */
    volatile uint32_t reg_grxfsiz;        /* 0x024 */
    volatile uint32_t reg_gnptxsts;       /* 0x02C */
    volatile uint32_t reg_hcfg;           /* 0x400 */
    volatile uint32_t reg_hfir;           /* 0x404 */
    volatile uint32_t reg_hfnum;          /* 0x408 */
    volatile uint32_t reg_hprt;           /* 0x440 */

    /* Enumeration / class-driver events */
    volatile uint32_t mount_count;          /* tuh_mount_cb: device fully configured */
    volatile uint32_t umount_count;         /* tuh_umount_cb calls                   */
    volatile uint32_t mounted_daddr;        /* address of last mounted device        */
    volatile uint32_t audio_mount_count;    /* tuh_audio_mount_cb calls              */
    volatile uint32_t audio_stream_count;   /* streams in the mounted UAC function   */
    volatile uint32_t audio_capture_streams;/* streams with capture (IN) direction   */
    volatile uint32_t audio_config_count;   /* configs on the chosen capture stream  */
    volatile uint32_t cfg0_rate;            /* first advertised config (rate/format/ */
    volatile uint32_t cfg0_format;          /*   channels). format: 1=S16_LE,        */
    volatile uint32_t cfg0_channels;        /*   2=S24_3LE, 3=S24_LE, 4=S32_LE       */
    volatile uint32_t cfg1_rate;
    volatile uint32_t cfg1_format;
    volatile uint32_t cfg1_channels;
    volatile uint32_t configure_attempts;
    volatile uint32_t configure_ok;
    volatile uint32_t start_submitted;      /* tuh_audio_start() returned true       */
    volatile uint32_t start_complete_ok;    /* START_COMPLETE with success           */
    volatile uint32_t start_complete_fail;  /* START_COMPLETE with error result      */
    volatile uint32_t xfer_fail_count;      /* TUH_AUDIO_EVENT_XFER_FAILED events    */

    /* Streaming payload counters */
    volatile uint32_t packet_count;         /* capture callbacks                     */
    volatile uint32_t byte_count;           /* sum of xferred_bytes                  */
    volatile uint32_t short_packet_count;   /* packets < 16 bytes                    */
    volatile uint32_t last_packet_bytes;
    volatile uint32_t last_packet_ms;       /* HAL_GetTick() at last capture packet  */
    volatile uint32_t mic_jump_count;       /* decoded samples with |diff| > 8000    */
} usb_debug_t;

extern usb_debug_t usb_debug;

void usb_debug_set_stage(uint32_t stage);
void usb_debug_snapshot(void);   /* call periodically from the main loop only */

#endif
