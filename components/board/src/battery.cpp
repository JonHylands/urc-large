#include "board/battery.h"

#include <cstring>

#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

namespace board {

namespace {
constexpr const char* TAG = "battery";
constexpr adc_channel_t kChannel = ADC_CHANNEL_3;  // GPIO4
constexpr adc_atten_t kAtten = ADC_ATTEN_DB_12;
constexpr int kSamples = 8;
constexpr float kDivider = 3.0f;
}  // namespace

esp_err_t Battery::init() {
    adc_oneshot_unit_init_cfg_t unit;
    std::memset(&unit, 0, sizeof(unit));
    unit.unit_id = ADC_UNIT_1;
    esp_err_t err = adc_oneshot_new_unit(&unit, &adc_);
    if (err != ESP_OK) return err;

    adc_oneshot_chan_cfg_t ch;
    std::memset(&ch, 0, sizeof(ch));
    ch.atten = kAtten;
    ch.bitwidth = ADC_BITWIDTH_DEFAULT;
    if ((err = adc_oneshot_config_channel(adc_, kChannel, &ch)) != ESP_OK) return err;

    adc_cali_curve_fitting_config_t cal;
    std::memset(&cal, 0, sizeof(cal));
    cal.unit_id = ADC_UNIT_1;
    cal.chan = kChannel;
    cal.atten = kAtten;
    cal.bitwidth = ADC_BITWIDTH_DEFAULT;
    if (adc_cali_create_scheme_curve_fitting(&cal, &cali_) != ESP_OK) {
        ESP_LOGW(TAG, "no ADC calibration in eFuse; readings will be rough");
        cali_ = nullptr;
    }
    return ESP_OK;
}

float Battery::volts() {
    if (!adc_) return -1.0f;
    int sum_mv = 0;
    for (int i = 0; i < kSamples; ++i) {
        int raw = 0, mv = 0;
        if (adc_oneshot_read(adc_, kChannel, &raw) != ESP_OK) return -1.0f;
        if (cali_) {
            adc_cali_raw_to_voltage(cali_, raw, &mv);
        } else {
            mv = raw * 3100 / 4095;  // rough fallback for 12 dB attenuation
        }
        sum_mv += mv;
    }
    return (sum_mv / float(kSamples)) / 1000.0f * kDivider * trim;
}

}  // namespace board
