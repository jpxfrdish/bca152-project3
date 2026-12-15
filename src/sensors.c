#include "sensors.h"
#include "node_config.h"
#include "dht11.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_idf_version.h"
#include "esp_log.h"

static const char *TAG = "sensors";

static adc_oneshot_unit_handle_t s_adc;
static volatile uint8_t          s_pir_latched;

#define LDR_ADC_UNIT     ADC_UNIT_1
#define LDR_ADC_CHANNEL  ADC_CHANNEL_6   /* GPIO34 */
#define LDR_SAMPLES      8

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 2, 0)
  #define LDR_ATTEN ADC_ATTEN_DB_12
#else
  #define LDR_ATTEN ADC_ATTEN_DB_11
#endif

/* PIR interrupt: only remember that motion happened */
static void IRAM_ATTR pir_isr(void *arg)
{
    s_pir_latched = 1;
}

esp_err_t sensors_init(void)
{
    /* DHT22 */
    dht11_init((gpio_num_t)PIN_DHT22);

    /* PIR */
    gpio_config_t pir = {
        .pin_bit_mask = 1ULL << PIN_PIR,
        .mode         = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .intr_type    = GPIO_INTR_POSEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&pir));
    esp_err_t e = gpio_install_isr_service(0);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return e;
    ESP_ERROR_CHECK(gpio_isr_handler_add((gpio_num_t)PIN_PIR, pir_isr, NULL));

    /* LDR on ADC1 (ADC2 does not work while Wi-Fi is on) */
    adc_oneshot_unit_init_cfg_t unit_cfg = { .unit_id = LDR_ADC_UNIT };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_cfg, &s_adc));
    adc_oneshot_chan_cfg_t ch_cfg = { .atten = LDR_ATTEN, .bitwidth = ADC_BITWIDTH_12 };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, LDR_ADC_CHANNEL, &ch_cfg));

    ESP_LOGI(TAG, "DHT22=GPIO%d PIR=GPIO%d LDR=GPIO%d", PIN_DHT22, PIN_PIR, PIN_LDR_AO);
    return ESP_OK;
}

uint8_t pir_read_and_clear(void)
{
    uint8_t now = (uint8_t)gpio_get_level((gpio_num_t)PIN_PIR);
    uint8_t m   = now | s_pir_latched;
    s_pir_latched = 0;
    return m;
}

esp_err_t ldr_read(int *raw, float *light_pct)
{
    int sum = 0;
    for (int i = 0; i < LDR_SAMPLES; i++) {
        int v;
        esp_err_t e = adc_oneshot_read(s_adc, LDR_ADC_CHANNEL, &v);
        if (e != ESP_OK) return e;
        sum += v;
    }
    int avg = sum / LDR_SAMPLES;
    float pct = avg * 100.0f / 4095.0f;
    if (LDR_AO_INVERTED) pct = 100.0f - pct;
    *raw = avg;
    *light_pct = pct;
    return ESP_OK;
}
