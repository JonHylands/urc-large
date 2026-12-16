#pragma once

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"

namespace board {

// Li-ion cell voltage on GPIO4 (ADC1_CH3) through a 1:3 divider.
class Battery {
public:
    esp_err_t init();
    // Averaged reading in volts; returns <0 on error.
    float volts();

    // Multiplier applied on top of the 3x divider. Waveshare's demo uses
    // 1/0.9945; adjust per board once measured against a meter.
    float trim = 1.0f / 0.9945f;

private:
    adc_oneshot_unit_handle_t adc_ = nullptr;
    adc_cali_handle_t cali_ = nullptr;
};

}  // namespace board
