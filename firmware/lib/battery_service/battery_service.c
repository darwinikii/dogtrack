#include <string.h>
#include <math.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "battery_service.h"

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#else
#error "This service requires ESP-IDF v5.0 or newer"
#endif

static const char *TAG = "BATTERY_SVC";

// ESP32-S3 default attenuation for 0 to ~3.1V range
#define BATTERY_ADC_ATTEN ADC_ATTEN_DB_12

/**
 * @brief Helper to map GPIO pin to ADC1/ADC2 unit and channel on ESP32-S3
 */
static esp_err_t get_adc_channel_from_gpio(gpio_num_t pin, adc_unit_t *unit, adc_channel_t *channel)
{
    if (!unit || !channel) {
        return ESP_ERR_INVALID_ARG;
    }

    switch (pin) {
        // --- ADC1 Kanalları ---
        case GPIO_NUM_1:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_0; return ESP_OK;
        case GPIO_NUM_2:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_1; return ESP_OK;
        case GPIO_NUM_3:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_2; return ESP_OK;
        case GPIO_NUM_4:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_3; return ESP_OK;
        case GPIO_NUM_5:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_4; return ESP_OK;
        case GPIO_NUM_6:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_5; return ESP_OK;
        case GPIO_NUM_7:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_6; return ESP_OK;
        case GPIO_NUM_8:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_7; return ESP_OK;
        case GPIO_NUM_9:  *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_8; return ESP_OK;
        case GPIO_NUM_10: *unit = ADC_UNIT_1; *channel = ADC_CHANNEL_9; return ESP_OK;

        // --- ADC2 Kanalları ---
        case GPIO_NUM_11: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_0; return ESP_OK;
        case GPIO_NUM_12: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_1; return ESP_OK;
        case GPIO_NUM_13: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_2; return ESP_OK;
        case GPIO_NUM_14: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_3; return ESP_OK;
        case GPIO_NUM_15: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_4; return ESP_OK; // Eski kodda eksikti
        case GPIO_NUM_16: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_5; return ESP_OK; // Eski kodda eksikti
        case GPIO_NUM_17: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_6; return ESP_OK;
        case GPIO_NUM_18: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_7; return ESP_OK;
        case GPIO_NUM_19: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_8; return ESP_OK;
        case GPIO_NUM_20: *unit = ADC_UNIT_2; *channel = ADC_CHANNEL_9; return ESP_OK;

        default:
            return ESP_ERR_INVALID_ARG; // Girilen pin bir ADC pini değilse
    }
}

/**
 * @brief Initialize ADC calibration for ESP-IDF v5
 */
static bool adc_calibration_init(adc_unit_t unit, adc_channel_t channel, adc_atten_t atten, adc_cali_handle_t *out_handle)
{
    adc_cali_handle_t handle = NULL;
    esp_err_t ret = ESP_FAIL;
    bool calibrated = false;

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    if (!calibrated) {
        ESP_LOGD(TAG, "Registering calibration scheme: Curve Fitting");
        adc_cali_curve_fitting_config_t cali_config = {
            .unit_id = unit,
            .chan = channel,
            .atten = atten,
            .bitwidth = ADC_BITWIDTH_DEFAULT,
        };
        ret = adc_cali_create_scheme_curve_fitting(&cali_config, &handle);
        if (ret == ESP_OK) {
            calibrated = true;
        }
    }
#endif

#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    if (!calibrated) {
        ESP_LOGD(TAG, "Registering calibration scheme: Line Fitting");
        adc_cali_line_fitting_config_t cali_config = {
            .unit_id = unit,
            .atten = atten,
            .bitwidth = ADC_BITWIDTH_DEFAULT,
        };
        ret = adc_cali_create_scheme_line_fitting(&cali_config, &handle);
        if (ret == ESP_OK) {
            calibrated = true;
        }
    }
#endif

    *out_handle = handle;
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Calibration successfully initialized");
    } else {
        ESP_LOGW(TAG, "Calibration initialization failed: %s. Will fallback to raw math.", esp_err_to_name(ret));
    }

    return calibrated;
}

static void adc_calibration_deinit(adc_cali_handle_t handle)
{
    if (handle == NULL) {
        return;
    }

    esp_err_t ret = ESP_ERR_NOT_SUPPORTED;

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    // Önce curve fitting silmeyi dene
    ret = adc_cali_delete_scheme_curve_fitting(handle);
    if (ret == ESP_OK) {
        ESP_LOGD(TAG, "Deregistered Curve Fitting calibration scheme");
        return;
    }
#endif

#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    // Curve fitting silinemediyse veya desteklenmiyorsa line fitting dene
    ret = adc_cali_delete_scheme_line_fitting(handle);
    if (ret == ESP_OK) {
        ESP_LOGD(TAG, "Deregistered Line Fitting calibration scheme");
        return;
    }
#endif

    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to deregister calibration scheme: %s", esp_err_to_name(ret));
    }
}

esp_err_t battery_service_init(battery_service_t *service, const battery_service_config_t *config)
{
    if (!service || !config) {
        return ESP_ERR_INVALID_ARG;
    }

    // Önce her şeyi sıfırla
    memset(service, 0, sizeof(battery_service_t));

    // 1. ADIM: Girdileri Doğrula (Hafıza ayırmadan önce kontrol et)
    adc_unit_t adc_unit;
    adc_channel_t adc_channel;
    esp_err_t err = get_adc_channel_from_gpio(config->read_pin, &adc_unit, &adc_channel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Invalid battery read pin. Must be an ADC pin: %d", config->read_pin);
        return err; // Hiçbir şey oluşturulmadığı için temizliğe gerek yok
    }

    // 2. ADIM: Mutex Oluştur
    service->mutex = xSemaphoreCreateMutex();
    if (!service->mutex) {
        ESP_LOGE(TAG, "Failed to create mutex");
        return ESP_ERR_NO_MEM;
    }

    // Yapılandırmayı kopyala
    memcpy(&service->config, config, sizeof(battery_service_config_t));
    service->adc_unit = adc_unit;
    service->adc_channel = adc_channel;

    // 3. ADIM: CD4027 Kontrol Pinlerini Ayarla
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = ((1ULL << config->set_pin) | (1ULL << config->reset_pin)),
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE
    };
    err = gpio_config(&io_conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure control GPIOs: %s", esp_err_to_name(err));
        goto init_fail_cleanup_mutex;
    }

    // Donanımın oturması ve parazitlerin sönümlenmesi için kısa bir bekleme
    esp_rom_delay_us(10);

    // Kontrol pinlerini güvenli başlangıç durumuna çek
    gpio_set_level(config->set_pin, 0);
    gpio_set_level(config->reset_pin, 0);
    esp_rom_delay_us(5);

    // Flip-flop'u OFF konumuna zorlamak için temiz bir Reset pulsu gönder
    gpio_set_level(config->reset_pin, 1);
    esp_rom_delay_us(50);
    gpio_set_level(config->reset_pin, 0);

    // 4. ADIM: ADC Oneshot Birimini Başlat
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = service->adc_unit,
        .clk_src = ADC_RTC_CLK_SRC_DEFAULT,
    };
    err = adc_oneshot_new_unit(&init_config, &service->adc_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize ADC unit: %s", esp_err_to_name(err));
        goto init_fail_cleanup_mutex;
    }

    // 5. ADIM: ADC Kanalını Ayarla
    adc_oneshot_chan_cfg_t chan_config = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = BATTERY_ADC_ATTEN,
    };
    err = adc_oneshot_config_channel(service->adc_handle, service->adc_channel, &chan_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure ADC channel: %s", esp_err_to_name(err));
        goto init_fail_cleanup_adc;
    }

    // Kalibrasyonu başlat
    service->cali_enabled = adc_calibration_init(service->adc_unit, service->adc_channel, BATTERY_ADC_ATTEN, &service->cali_handle);
    service->state = BATTERY_STATE_NORMAL;
    service->last_vbat_mv = 0;
    service->is_initialized = true;

    ESP_LOGI(TAG, "Battery Service Initialized Successfully");
    return ESP_OK;

// Hata durumlarında basamaklı (cascade) temizlik blokları (GOTO Pattern)
init_fail_cleanup_adc:
    adc_oneshot_del_unit(service->adc_handle);

init_fail_cleanup_mutex:
    vSemaphoreDelete(service->mutex);
    memset(service, 0, sizeof(battery_service_t)); // Nesneyi tamamen geçersiz kıl sızıntıyı önle
    return err;
}

esp_err_t battery_service_read(battery_service_t *service, uint16_t *out_vbat_mv)
{
    if (!service || !service->is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(service->mutex, portMAX_DELAY);

    // 1. CD4027 SET pinini HIGH yap (Voltaj bölücü aktif)
    ESP_LOGD(TAG, "[FF] SET=1 → Voltage divider ON");
    gpio_set_level(service->config.set_pin, 1);

    // 2. Voltajın ve RC filtrenin oturması için bekle
    vTaskDelay(pdMS_TO_TICKS(50));

    // 3. Çoklu ADC örneklemesi ve Ham Veri Loglaması
    #define BAT_SAMPLE_COUNT  8
    #define BAT_DISCARD_COUNT 1 

    int samples[BAT_SAMPLE_COUNT];
    int valid_count = 0;
    esp_err_t err = ESP_OK;

    for (int i = 0; i < BAT_SAMPLE_COUNT; i++) {
        int raw = 0;
        err = adc_oneshot_read(service->adc_handle, service->adc_channel, &raw);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "ADC raw read failed at sample %d: %s", i, esp_err_to_name(err));
            break;
        }
        samples[valid_count++] = raw;
        
        // İSTEDİĞİNİZ LOG: Her bir ham örneği tek tek ekrana basar
        ESP_LOGI(TAG, "Sample [%d] Raw ADC Value: %d", i, raw);
        
        esp_rom_delay_us(200);
    }

    // 4. CD4027 RESET pulsu ile voltaj bölücüyü kapat (Sızıntı akım koruması)
    gpio_set_level(service->config.set_pin, 0);
    esp_rom_delay_us(50); 
    gpio_set_level(service->config.reset_pin, 1);
    esp_rom_delay_us(500);
    gpio_set_level(service->config.reset_pin, 0);
    ESP_LOGD(TAG, "[FF] RESET pulse done → Voltage divider OFF");

    // Okuma hatası kontrolü
    if (err != ESP_OK || valid_count == 0) {
        ESP_LOGE(TAG, "Failed to complete ADC reading");
        xSemaphoreGive(service->mutex);
        return err;
    }

    // Sıralama algoritması (Insertion Sort)
    for (int i = 1; i < valid_count; i++) {
        int key = samples[i], j = i - 1;
        while (j >= 0 && samples[j] > key) { samples[j+1] = samples[j]; j--; }
        samples[j+1] = key;
    }

    // Uç değerleri kırp ve orta değerlerin ortalamasını al
    int trim_start = (valid_count > BAT_DISCARD_COUNT * 2) ? BAT_DISCARD_COUNT : 0;
    int trim_end   = (valid_count > BAT_DISCARD_COUNT * 2) ? valid_count - BAT_DISCARD_COUNT : valid_count;
    int64_t sum = 0;
    for (int i = trim_start; i < trim_end; i++) {
        sum += samples[i];
    }
    int raw_val = (int)(sum / (trim_end - trim_start));

    // Kalibrasyon şemasına göre mV dönüşümü
    int voltage_mv = 0;
    if (service->cali_enabled) {
        err = adc_cali_raw_to_voltage(service->cali_handle, raw_val, &voltage_mv);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Calibration failed, falling back to math");
            voltage_mv = (raw_val * 3100) / 4095;
        }
    } else {
        voltage_mv = (raw_val * 3100) / 4095;
    }

    // !!! DÜZELTME VE UYARI !!! 
    // Eğer donanımda 10K-10K direnç bölücü varsa gerçek pil voltajı için çarpmanız gerekir.
    // Örnek: uint16_t vbat_mv = voltage_mv * 2;
    uint16_t vbat_mv = voltage_mv; 

    // HATA DÜZELTMESİ: Son voltaj değerini yapıya kaydet (Artık get_last_voltage doğru çalışacak)
    service->last_vbat_mv = vbat_mv;

    ESP_LOGI(TAG, "Trimmed-Mean Raw: %d | Calibrated Pin Voltage: %d mV | Final Battery: %u mV",
             raw_val, voltage_mv, vbat_mv);

    // 5. Durum Kontrolü ve Geçiş Analizi
    battery_state_t prev_state = service->state;
    battery_state_t new_state = BATTERY_STATE_NORMAL;

    if (vbat_mv <= service->config.critical_threshold_mv) {
        new_state = BATTERY_STATE_CRITICAL;
    } else if (vbat_mv <= service->config.low_threshold_mv) {
        new_state = BATTERY_STATE_LOW;
    } else {
        new_state = BATTERY_STATE_NORMAL;
    }

    // Durum değiştiyse ve callback tanımlıysa tetikle
    if (new_state != prev_state) {
        service->state = new_state;
        ESP_LOGW(TAG, "Battery state changed: %d -> %d (vbat = %u mV)", prev_state, new_state, vbat_mv);
        
        if (service->config.on_event) {
            battery_event_t event = (new_state == BATTERY_STATE_CRITICAL) ? BATTERY_EVENT_CRITICAL : BATTERY_EVENT_LOW;
            
            if (new_state == BATTERY_STATE_CRITICAL || new_state == BATTERY_STATE_LOW) {
                // HATA DÜZELTMESİ: Mutex'i bırakıp callback'i çağırıyoruz ve fonksiyonu
                // kilitlenme veya sızıntı yaratmadan tek bir noktadan bitiriyoruz.
                xSemaphoreGive(service->mutex);
                service->config.on_event(event, vbat_mv, service->config.user_data);
                
                if (out_vbat_mv) {
                    *out_vbat_mv = vbat_mv;
                }
                return ESP_OK; 
            }
        }
    }

    if (out_vbat_mv) {
        *out_vbat_mv = vbat_mv;
    }

    // Normal çıkış: Mutex güvenle serbest bırakılır
    xSemaphoreGive(service->mutex);
    return ESP_OK;
}

esp_err_t battery_service_deinit(battery_service_t *service)
{
    if (!service || !service->is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(service->mutex, portMAX_DELAY);

    if (service->cali_enabled) {
        adc_calibration_deinit(service->cali_handle);
        service->cali_enabled = false;
    }

    adc_oneshot_del_unit(service->adc_handle);
    service->is_initialized = false;

    xSemaphoreGive(service->mutex);
    vSemaphoreDelete(service->mutex);
    service->mutex = NULL;

    ESP_LOGI(TAG, "Battery Service Deinitialized");
    return ESP_OK;
}

uint16_t battery_service_get_last_voltage(battery_service_t *service)
{
    if (!service || !service->is_initialized) {
        return 0;
    }
    return service->last_vbat_mv;
}

battery_state_t battery_service_get_state(battery_service_t *service)
{
    if (!service || !service->is_initialized) {
        return BATTERY_STATE_NORMAL;
    }
    return service->state;
}
