#include "dac_output.h"
#include "stm32h7xx_hal.h"

static DAC_HandleTypeDef hdac1;
static TIM_HandleTypeDef htim6;
static pcm_ring16_t *audio_ring;
static uint32_t underrun_count;

static uint16_t pcm_to_dac(int16_t sample)
{
    int32_t code = ((int32_t)sample + 32768) * 4095 / 65535;
    if (code < 0) code = 0;
    if (code > 4095) code = 4095;
    return (uint16_t)code;
}

void dac_output_init(pcm_ring16_t *ring)
{
    audio_ring = ring;
    underrun_count = 0;

    __HAL_RCC_GPIOA_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_4;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    __HAL_RCC_DAC12_CLK_ENABLE();

    hdac1.Instance = DAC1;
    HAL_DAC_Init(&hdac1);

    DAC_ChannelConfTypeDef dac_config = {0};
    dac_config.DAC_SampleAndHold = DAC_SAMPLEANDHOLD_DISABLE;
    dac_config.DAC_Trigger = DAC_TRIGGER_SOFTWARE;
    dac_config.DAC_OutputBuffer = DAC_OUTPUTBUFFER_ENABLE;
    dac_config.DAC_ConnectOnChipPeripheral = DAC_CHIPCONNECT_DISABLE;
    dac_config.DAC_UserTrimming = DAC_TRIMMING_FACTORY;
    HAL_DAC_ConfigChannel(&hdac1, &dac_config, DAC_CHANNEL_1);

    __HAL_RCC_TIM6_CLK_ENABLE();

    htim6.Instance = TIM6;
    htim6.Init.Prescaler = 0;
    htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim6.Init.Period = 4999;
    htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    HAL_TIM_Base_Init(&htim6);

    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
}

void dac_output_start(void)
{
    HAL_DAC_Start(&hdac1, DAC_CHANNEL_1);
    HAL_DAC_SetValue(&hdac1, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 2048);
    HAL_TIM_Base_Start_IT(&htim6);
}

uint32_t dac_output_underrun_count(void)
{
    return underrun_count;
}

void dac_output_timer_handler(void)
{
    if (__HAL_TIM_GET_FLAG(&htim6, TIM_FLAG_UPDATE) == RESET)
    {
        return;
    }
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);

    int16_t sample;
    if (audio_ring_available(audio_ring) > 0u)
    {
        audio_ring_read(audio_ring, &sample, 1u);
    }
    else
    {
        underrun_count++;
        sample = 0;
    }

    HAL_DAC_SetValue(&hdac1, DAC_CHANNEL_1, DAC_ALIGN_12B_R, pcm_to_dac(sample));
}
