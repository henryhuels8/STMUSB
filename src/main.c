#include "stm32h7xx_hal.h"
#include "tusb.h"
#include "usb_debug.h"
#include "audio_ring.h"
#include "usb_microphone.h"
#include "dac_output.h"
#include "adc_meter.h"
#include "audio_activity.h"
#include "audio_stream.h"
#include "uart_audio.h"
#include <stdio.h>

#define LED_GPIO_PORT GPIOG
#define LED_PIN GPIO_PIN_7

/* PG7 LED is active-low: 3.3V -> LED2 -> R10 (1K) -> PG7 (schematic page 1). */
#define LED_ON()  HAL_GPIO_WritePin(LED_GPIO_PORT, LED_PIN, GPIO_PIN_RESET)
#define LED_OFF() HAL_GPIO_WritePin(LED_GPIO_PORT, LED_PIN, GPIO_PIN_SET)

static pcm_ring16_t mic_ring;
static audio_activity_t usb_activity;    /* Demo 1: native USB host audio   */
static audio_activity_t uart_activity;   /* Demo 2: PCM over UART fallback  */

static void SystemClock_Config(void);
static void LED_Init(void);
static void USB_Host_GPIO_Init(void);
void Error_Handler(void);

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    LED_Init();
    audio_ring_init(&mic_ring);
    audio_activity_init(&usb_activity);
    audio_activity_init(&uart_activity);
    audio_stream_init();

    USB_Host_GPIO_Init();
    usb_debug_set_stage(USB_STAGE_CLOCKS_OK);

    dac_output_init(&mic_ring);
    adc_meter_init();
    uart_audio_init();

    tusb_rhport_init_t host_init = {
        .role = TUSB_ROLE_HOST,
        .speed = TUSB_SPEED_FULL
    };
    if (!tusb_init(BOARD_TUH_RHPORT, &host_init))
    {
        usb_debug_set_stage(USB_STAGE_TUSB_INIT_FAILED);
        while (1)
        {
            HAL_GPIO_TogglePin(LED_GPIO_PORT, LED_PIN);
            HAL_Delay(100);
        }
    }
    usb_debug_set_stage(USB_STAGE_TUSB_INIT_OK);

    usb_microphone_init(&mic_ring, &usb_activity);
    dac_output_start();
    adc_meter_start();

    uint32_t led_time = HAL_GetTick();
    usb_debug_set_stage(USB_STAGE_HOST_LOOP);

    while (1)
    {
        tuh_task();
        usb_debug.tuh_task_count++;
        usb_microphone_task();
        uart_audio_task(&uart_activity);
        adc_meter_update();

        const uint32_t now = HAL_GetTick();
        const usb_mic_state_t mic_state = usb_microphone_state();

        /* Amplitude demos take priority over status blink patterns. */
        if (mic_state == USB_MIC_STATE_STREAMING)
        {
            /* Demo 1 (primary): LED follows real USB microphone audio. */
            if (audio_activity_led(&usb_activity, now)) LED_ON(); else LED_OFF();
        }
        else if (uart_audio_active(now))
        {
            /* Demo 2 (fallback): LED follows real mic PCM received over UART. */
            if (audio_activity_led(&uart_activity, now)) LED_ON(); else LED_OFF();
        }

        if ((uint32_t)(now - led_time) >= 100u)
        {
            led_time = now;
            usb_debug.heartbeat++;
            usb_debug_snapshot();

            /* Live host-state diagnostics on USART1 TX (PA9), 2 Hz.
             * Suppressed while binary audio streaming owns the UART. */
            static uint32_t diag_div;
            if (++diag_div >= 5u)
            {
                diag_div = 0;
                if (!uart_audio_binary_mode())
                {
                    printf("stage=%lu cmod=%lu phy=%lu gint=%lu "
                       "hprt=%08lX pcsts=%lu hfnum=%lu irq=%lu "
                       "mnt=%lu amnt=%lu cfg=%lu ok=%lu pk=%lu "
                       "peak=%lu maxpk=%lu jmp=%lu\r\n",
                       (unsigned long)usb_debug.stage,
                       (unsigned long)((usb_debug.reg_gintsts >> 1) & 1u),
                       (unsigned long)((usb_debug.reg_gccfg >> 16) & 1u),
                       (unsigned long)(usb_debug.reg_gahbcfg & 1u),
                       (unsigned long)usb_debug.reg_hprt,
                       (unsigned long)(usb_debug.reg_hprt & 1u),
                       (unsigned long)(usb_debug.reg_hfnum & 0xFFFFu),
                       (unsigned long)usb_debug.irq_count,
                       (unsigned long)usb_debug.mount_count,
                       (unsigned long)usb_debug.audio_mount_count,
                       (unsigned long)usb_debug.audio_config_count,
                       (unsigned long)usb_debug.configure_ok,
                       (unsigned long)usb_debug.packet_count,
                       (unsigned long)usb_activity.current_peak,
                       (unsigned long)usb_activity.max_peak,
                       (unsigned long)usb_debug.mic_jump_count);
                }
            }

            /* Root port reports a device before enumeration completes */
            if (usb_debug.stage < USB_STAGE_DEVICE_MOUNTED &&
                (usb_debug.reg_hprt & 0x1u) != 0u)
            {
                usb_debug_set_stage(USB_STAGE_PORT_CONNECT);
            }

            /* Status patterns only when no amplitude demo owns the LED */
            if (mic_state != USB_MIC_STATE_STREAMING && !uart_audio_active(now))
            {
                if (mic_state == USB_MIC_STATE_MOUNTED)
                {
                    HAL_GPIO_TogglePin(LED_GPIO_PORT, LED_PIN);
                }
                else
                {
                    static uint32_t disconnected_ticks;
                    disconnected_ticks++;
                    if ((disconnected_ticks % 10u) == 1u)
                    {
                        LED_ON();
                    }
                    else
                    {
                        LED_OFF();
                    }
                }
            }
        }
    }
}

static void LED_Init(void)
{
    __HAL_RCC_GPIOG_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = LED_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_GPIO_PORT, &gpio);
    LED_OFF();
}

static void USB_Host_GPIO_Init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_11 | GPIO_PIN_12;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF10_OTG1_HS;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* PA10 (USB ID) is intentionally left for USART1_RX: forced-host mode
     * (GUSBCFG.FHMOD) does not use the ID pin, and TinyUSB disables VBUS
     * sensing in host mode, so no additional USB pins are required. */

    __HAL_RCC_USB1_OTG_HS_CLK_ENABLE();
    HAL_PWREx_EnableUSBVoltageDetector();
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef rcc_osc = {0};
    RCC_ClkInitTypeDef rcc_clk = {0};

    HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY))
    {
    }

    rcc_osc.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_HSI48;
    rcc_osc.HSEState = RCC_HSE_ON;
    rcc_osc.HSI48State = RCC_HSI48_ON;
    rcc_osc.PLL.PLLState = RCC_PLL_ON;
    rcc_osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    rcc_osc.PLL.PLLM = 5;
    rcc_osc.PLL.PLLN = 192;
    rcc_osc.PLL.PLLP = 2;
    rcc_osc.PLL.PLLQ = 15;
    rcc_osc.PLL.PLLR = 2;
    rcc_osc.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;
    rcc_osc.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
    rcc_osc.PLL.PLLFRACN = 0;
    if (HAL_RCC_OscConfig(&rcc_osc) != HAL_OK)
    {
        Error_Handler();
    }

    rcc_clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                        RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 |
                        RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    rcc_clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    rcc_clk.SYSCLKDivider = RCC_SYSCLK_DIV1;
    rcc_clk.AHBCLKDivider = RCC_HCLK_DIV2;
    rcc_clk.APB3CLKDivider = RCC_APB3_DIV2;
    rcc_clk.APB1CLKDivider = RCC_APB1_DIV2;
    rcc_clk.APB2CLKDivider = RCC_APB2_DIV2;
    rcc_clk.APB4CLKDivider = RCC_APB4_DIV2;

    if (HAL_RCC_ClockConfig(&rcc_clk, FLASH_LATENCY_4) != HAL_OK)
    {
        Error_Handler();
    }

    RCC_PeriphCLKInitTypeDef periph_clk = {0};
    periph_clk.PeriphClockSelection = RCC_PERIPHCLK_USB;
    /* PLL3Q from the 25 MHz HSE crystal: 25/5*48/5 = 48.000 MHz.
     * Crystal-derived, ppm-accurate; replaces HSI48 for USB. */
    periph_clk.PLL3.PLL3M = 5;
    periph_clk.PLL3.PLL3N = 48;
    periph_clk.PLL3.PLL3P = 2;
    periph_clk.PLL3.PLL3Q = 5;
    periph_clk.PLL3.PLL3R = 2;
    periph_clk.PLL3.PLL3RGE = RCC_PLL3VCIRANGE_2;
    periph_clk.PLL3.PLL3VCOSEL = RCC_PLL3VCOWIDE;
    periph_clk.PLL3.PLL3FRACN = 0;
    periph_clk.UsbClockSelection = RCC_USBCLKSOURCE_PLL3;
    if (HAL_RCCEx_PeriphCLKConfig(&periph_clk) != HAL_OK)
    {
        Error_Handler();
    }
}

uint32_t tusb_time_millis_api(void)
{
    return HAL_GetTick();
}

void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}
