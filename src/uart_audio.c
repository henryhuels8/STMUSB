#include "uart_audio.h"
#include "stm32h7xx_hal.h"

volatile uint32_t uart_audio_byte_count;
volatile uint32_t uart_audio_block_count;
volatile uint32_t uart_audio_sync_fail_count;
volatile uint32_t uart_audio_overrun_count;
volatile uint32_t uart_audio_last_block_ms;

static UART_HandleTypeDef huart1;

/* Byte ring filled by the RX interrupt, drained by uart_audio_task(). */
#define UART_RX_RING_SIZE 1024u
static volatile uint8_t rx_ring[UART_RX_RING_SIZE];
static volatile uint32_t rx_wr;
static uint32_t rx_rd;
static uint8_t rx_byte;

/* TX ring drained by the TX-complete interrupt; producers never block. */
#define UART_TX_RING_SIZE 2048u
static volatile uint8_t tx_ring[UART_TX_RING_SIZE];
static volatile uint32_t tx_wr;
static volatile uint32_t tx_rd;
static bool tx_active;
static uint16_t tx_len_current;

/* When true: binary audio streaming mode. Text output is suppressed. */
static volatile bool binary_mode;

void uart_audio_set_binary_mode(bool on)
{
    binary_mode = on;
}

bool uart_audio_binary_mode(void)
{
    return binary_mode;
}

void uart_audio_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();

    /* PA9 = USART1_TX, PA10 = USART1_RX (serial header, via R5/R6 0R).
     * NOTE: PA10 doubles as USB1_OTG_HS_ID, but in forced-host mode the ID
     * pin is unused, so this does not conflict with the USB host path. */
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &gpio);

    huart1.Instance = USART1;
    /* 115200 8N1: the UNO R3 USB-serial bridge cannot hit 460800 accurately
     * from its 16 MHz crystal; 115200 has ~2% error and is reliable. */
    huart1.Init.BaudRate = 115200;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    HAL_UART_Init(&huart1);

    HAL_NVIC_SetPriority(USART1_IRQn, 4, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);

    HAL_UART_Receive_IT(&huart1, &rx_byte, 1u);
}

void uart_audio_irq_handler(void)
{
    HAL_UART_IRQHandler(&huart1);
}

static void uart_tx_kick(void)
{
    if (tx_active)
    {
        return;
    }
    const uint32_t rd = tx_rd;
    const uint32_t wr = tx_wr;
    if (rd == wr)
    {
        return;
    }
    const uint32_t offset = rd % UART_TX_RING_SIZE;
    uint32_t len = wr - rd;
    const uint32_t contig = UART_TX_RING_SIZE - offset;
    if (len > contig)
    {
        len = contig;
    }
    tx_len_current = (uint16_t)len;
    tx_active = true;
    if (HAL_UART_Transmit_IT(&huart1, (uint8_t *)&tx_ring[offset], (uint16_t)len) != HAL_OK)
    {
        tx_active = false;   /* drop the chunk rather than blocking */
        tx_rd = wr;
    }
}

uint32_t uart_audio_write_nb(const uint8_t *data, uint32_t len)
{
    const uint32_t wr = tx_wr;
    const uint32_t rd = tx_rd;
    const uint32_t free_space = UART_TX_RING_SIZE - (wr - rd);
    const uint32_t accept = (len <= free_space) ? len : free_space;

    for (uint32_t i = 0; i < accept; ++i)
    {
        tx_ring[(wr + i) % UART_TX_RING_SIZE] = data[i];
    }
    tx_wr = wr + accept;

    if (!tx_active)
    {
        uart_tx_kick();
    }
    return accept;
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart1)
    {
        return;
    }
    tx_rd += tx_len_current;
    tx_active = false;
    uart_tx_kick();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart1)
    {
        return;
    }
    tx_active = false;
    /* Re-arm RX in case the error (e.g. noise on the line) stopped it. */
    HAL_UART_Receive_IT(&huart1, &rx_byte, 1u);
}

/* Diagnostics: printf() output goes to USART1 TX (PA9) at 460800 8N1. */
void uart_audio_debug_write(const uint8_t *data, uint16_t len)
{
    HAL_UART_Transmit(&huart1, (uint8_t *)data, len, 100u);
}

int _write(int fd, char *ptr, int len)
{
    (void)fd;
    if (len > 0 && !binary_mode)
    {
        uart_audio_debug_write((const uint8_t *)ptr, (uint16_t)len);
    }
    return len;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart1)
    {
        return;
    }

    const uint32_t next = (rx_wr + 1u) % UART_RX_RING_SIZE;
    if (next == rx_rd)
    {
        uart_audio_overrun_count++;
    }
    else
    {
        rx_ring[rx_wr] = rx_byte;
        rx_wr = next;
        uart_audio_byte_count++;
    }

    HAL_UART_Receive_IT(&huart1, &rx_byte, 1u);
}

bool uart_audio_active(uint32_t now_ms)
{
    return (uart_audio_block_count > 0u) &&
           ((uint32_t)(now_ms - uart_audio_last_block_ms) <= 300u);
}

void uart_audio_task(audio_activity_t *activity)
{
    enum { SYNC_1, SYNC_2, PAYLOAD } static state = SYNC_1;
    static uint8_t payload[UART_AUDIO_BLOCK_SAMPLES * 2u];
    static uint32_t payload_len;

    while (rx_rd != rx_wr)
    {
        const uint8_t byte = rx_ring[rx_rd];
        rx_rd = (rx_rd + 1u) % UART_RX_RING_SIZE;

        switch (state)
        {
        case SYNC_1:
            if (byte == 0x55u)
            {
                state = SYNC_2;
            }
            else if (byte == 'S')   /* host command: start binary audio streaming */
            {
                binary_mode = true;
            }
            else if (byte == 'Q')   /* host command: stop streaming, resume text */
            {
                binary_mode = false;
            }
            break;

        case SYNC_2:
            if (byte == 0xAAu)
            {
                state = PAYLOAD;
                payload_len = 0;
            }
            else
            {
                uart_audio_sync_fail_count++;
                state = (byte == 0x55u) ? SYNC_2 : SYNC_1;
            }
            break;

        case PAYLOAD:
            payload[payload_len++] = byte;
            if (payload_len >= sizeof(payload))
            {
                state = SYNC_1;
                uart_audio_block_count++;
                uart_audio_last_block_ms = HAL_GetTick();

                int16_t samples[UART_AUDIO_BLOCK_SAMPLES];
                for (uint32_t i = 0; i < UART_AUDIO_BLOCK_SAMPLES; ++i)
                {
                    samples[i] = (int16_t)((uint16_t)payload[i * 2u] |
                                           ((uint16_t)payload[i * 2u + 1u] << 8));
                }
                audio_activity_feed(activity, samples, UART_AUDIO_BLOCK_SAMPLES,
                                    uart_audio_last_block_ms);
            }
            break;
        }
    }
}
