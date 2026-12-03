/* Cortex-M7 exception and peripheral handlers. */
#include "stm32h7xx_hal.h"
#include "tusb.h"
#include "usb_debug.h"
#include "dac_output.h"
#include "adc_meter.h"
#include "uart_audio.h"

void NMI_Handler(void)
{
    while (1)
    {
    }
}

void HardFault_Handler(void)
{
    while (1)
    {
    }
}

void MemManage_Handler(void)
{
    while (1)
    {
    }
}

void BusFault_Handler(void)
{
    while (1)
    {
    }
}

void UsageFault_Handler(void)
{
    while (1)
    {
    }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

void OTG_HS_IRQHandler(void)
{
    usb_debug.irq_count++;
    tusb_int_handler(1, true);
}

void TIM6_DAC_IRQHandler(void)
{
    dac_output_timer_handler();
}

void USART1_IRQHandler(void)
{
    uart_audio_irq_handler();
}

void DMA1_Stream0_IRQHandler(void)
{
    adc_meter_dma_handler();
}
