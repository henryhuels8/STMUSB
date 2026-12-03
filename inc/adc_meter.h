#ifndef ADC_METER_H
#define ADC_METER_H

#include <stdint.h>

#define ADC_BUFFER_FRAMES 4096u

void adc_meter_init(void);
void adc_meter_start(void);
void adc_meter_dma_handler(void);
void adc_meter_update(void);
uint16_t adc_meter_get_peak(void);
uint32_t adc_meter_get_rms(void);

#endif
