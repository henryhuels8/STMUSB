#include "usb_debug.h"
#include "stm32h7xx_hal.h"

usb_debug_t usb_debug;

void usb_debug_set_stage(uint32_t stage)
{
    usb_debug.stage = stage;
}

void usb_debug_snapshot(void)
{
    USB_OTG_GlobalTypeDef *usb = USB_OTG_HS;
    const uint32_t base = (uint32_t)usb;

    usb_debug.reg_gotgctl  = usb->GOTGCTL;
    usb_debug.reg_gahbcfg  = usb->GAHBCFG;
    usb_debug.reg_gusbcfg  = usb->GUSBCFG;
    usb_debug.reg_grstctl  = usb->GRSTCTL;
    usb_debug.reg_gintsts  = usb->GINTSTS;
    usb_debug.reg_gintmsk  = usb->GINTMSK;
    usb_debug.reg_gccfg    = usb->GCCFG;
    usb_debug.reg_grxfsiz  = usb->GRXFSIZ;
    usb_debug.reg_gnptxsts = usb->HNPTXSTS;

    usb_debug.reg_hcfg     = *(__IO uint32_t *)(base + USB_OTG_HOST_BASE + 0x00u);
    usb_debug.reg_hfir     = *(__IO uint32_t *)(base + USB_OTG_HOST_BASE + 0x04u);
    usb_debug.reg_hfnum    = *(__IO uint32_t *)(base + USB_OTG_HOST_BASE + 0x08u);
    usb_debug.reg_hprt     = *(__IO uint32_t *)(base + USB_OTG_HOST_PORT_BASE);
}
