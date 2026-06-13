#include "light_control.h"
#include "sensor_manager.h"
#include "config.h"
#include "web_server.h"
#include "settings.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include <time.h>
#include <string.h>

static const char *LT_TAG = "LIGHT_CTRL";

// Структура для хранения интервала освещенности (только здесь)
typedef struct {
    float lux;
    uint32_t timestamp;
} light_sample_t;

// Параметры управления (только динамические данные)
typedef struct {
    float current_dli;
    float avg_lux_last_10min;
    light_sample_t samples[60];
    int sample_index;
    int sample_count;
    float total_dli_today;
    float max_lux_today;
    uint32_t last_calculation;
} light_control_data_t;

static light_control_data_t light_data = {
    .current_dli = 0.0,
    .avg_lux_last_10min = 0.0,
    .sample_index = 0,
    .sample_count = 0,
    .total_dli_today = 0.0,
    .max_lux_today = 0.0,
    .last_calculation = 0
};

// Коэффициент для расчета DLI (2.222e-7 для 10-секундного интервала)
const float DLI_FACTOR = 0.0000002222f;

// Функция для сброса DLI данных
void reset_dli_data(void)
{
    light_data.current_dli = 0.0;
    light_data.total_dli_today = 0.0;
    light_data.sample_count = 0;
    light_data.sample_index = 0;
    light_data.max_lux_today = 0.0;
    memset(light_data.samples, 0, sizeof(light_data.samples));
    ESP_LOGI(LT_TAG, "DLI data reset");
}

// Инициализация управления освещением
void init_light_control(void)
{
    system_settings_t *settings = get_settings();
    ESP_LOGI(LT_TAG, "Initializing light control system");
    ESP_LOGI(LT_TAG, "Schedule: %02d:%02d - %02d:%02d", 
             settings->light.start_hour, settings->light.start_minute,
             settings->light.end_hour, settings->light.end_minute);
    ESP_LOGI(LT_TAG, "DLI target: %.1f mol/m²/day", settings->light.dli_target);
    ESP_LOGI(LT_TAG, "Light threshold: %d lux", settings->light.light_threshold);
    ESP_LOGI(LT_TAG, "Auto mode: %s", settings->light.auto_mode ? "ON" : "OFF");
    
    memset(light_data.samples, 0, sizeof(light_data.samples));
}

// Проверка расписания работы (использует настройки)
bool check_light_schedule(void)
{
    system_settings_t *settings = get_settings();
    time_t now = time(NULL);
    struct tm *timeinfo = localtime(&now);
    
    int current_minutes = timeinfo->tm_hour * 60 + timeinfo->tm_min;
    int start_minutes = settings->light.start_hour * 60 + settings->light.start_minute;
    int end_minutes = settings->light.end_hour * 60 + settings->light.end_minute;
    
    return (current_minutes >= start_minutes && current_minutes < end_minutes);
}

static uint32_t get_current_time_seconds(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000ULL);
}

// Обновление средней освещенности за 10 минут
void update_average_light(float lux)
{
    uint32_t now = get_current_time_seconds();
    
    light_data.samples[light_data.sample_index].lux = lux;
    light_data.samples[light_data.sample_index].timestamp = now;
    light_data.sample_index = (light_data.sample_index + 1) % 60;
    
    if (light_data.sample_count < 60) {
        light_data.sample_count++;
    }
    
    float sum = 0;
    int count = 0;
    uint32_t cutoff = now - 600;
    
    for (int i = 0; i < light_data.sample_count; i++) {
        if (light_data.samples[i].timestamp > cutoff) {
            sum += light_data.samples[i].lux;
            count++;
        }
    }
    
    if (count > 0) {
        light_data.avg_lux_last_10min = sum / count;
    }
    
    if (lux > light_data.max_lux_today) {
        light_data.max_lux_today = lux;
    }
}

// Получить состояние света (Rele 1)
bool is_light_active(void)
{
    return !rele1_state;
}

// Установить состояние Rele 1
void set_light_active(bool active)
{
    if (active != is_light_active()) {
        rele1_state = !active;  // active=true -> rele1_state=false -> реле ВКЛЮЧЕНО
        gpio_set_level(RELE1_PIN, rele1_state ? 1 : 0);
        
        system_settings_t *settings = get_settings();
        ESP_LOGI(LT_TAG, "💡 Light %s - Lux: %.0f, Avg10min: %.0f, DLI: %.3f/%.1f", 
                 active ? "ON" : "OFF", 
                 sensor_data.light_level,
                 light_data.avg_lux_last_10min,
                 light_data.current_dli, 
                 settings->light.dli_target);
    }
}

// Расчет DLI и управление реле
void calculate_and_control_dli(float lux)
{
    system_settings_t *settings = get_settings();
    
    // Если автоматический режим выключен - не управляем
    if (!settings->light.auto_mode) {
        return;
    }
    
    uint32_t now = get_current_time_seconds();
    bool in_schedule = check_light_schedule();
    bool should_be_active = false;
    
    update_average_light(lux);
    
    if (now - light_data.last_calculation >= 10) {
        float dli_increment = lux * DLI_FACTOR;
        light_data.current_dli += dli_increment;
        light_data.total_dli_today += dli_increment;
        light_data.last_calculation = now;
        
        ESP_LOGD(LT_TAG, "Lux: %.1f, DLI increment: %.6f, Total DLI: %.3f", 
                 lux, dli_increment, light_data.current_dli);
    }
    
    if (in_schedule) {
        // Включаем, если НЕ достигнут целевой DLI
        if (light_data.current_dli < settings->light.dli_target) {
            should_be_active = true;  // Включаем досветку
            ESP_LOGD(LT_TAG, "DLI not reached: %.2f < %.1f, light ON", 
                     light_data.current_dli, settings->light.dli_target);
            
            // Дополнительная проверка: если очень темно, тоже включаем
            if (light_data.avg_lux_last_10min < settings->light.light_threshold) {
                ESP_LOGD(LT_TAG, "Low light: %.0f lux (< %d), light ON", 
                         light_data.avg_lux_last_10min, settings->light.light_threshold);
            }
        } else {
            // Достигнут целевой DLI - выключаем
            should_be_active = false;
            ESP_LOGD(LT_TAG, "DLI target reached: %.2f >= %.1f, light OFF", 
                     light_data.current_dli, settings->light.dli_target);
        }
    } else {
        // Вне рабочего времени - выключаем
        should_be_active = false;
        ESP_LOGD(LT_TAG, "Outside schedule, light OFF");
    }
    
    set_light_active(should_be_active);
}

// Сброс ежедневной статистики
void reset_daily_stats(void)
{
    static int last_day = -1;
    time_t now = time(NULL);
    struct tm *timeinfo = localtime(&now);
    
    if (last_day != timeinfo->tm_yday) {
        system_settings_t *settings = get_settings();
        ESP_LOGI(LT_TAG, "=== Daily Light Report ===");
        ESP_LOGI(LT_TAG, "Total DLI: %.2f mol/m²", light_data.total_dli_today);
        ESP_LOGI(LT_TAG, "Max lux: %.0f", light_data.max_lux_today);
        ESP_LOGI(LT_TAG, "Target DLI: %.1f", settings->light.dli_target);
        ESP_LOGI(LT_TAG, "Final state: %s", is_light_active() ? "ON" : "OFF");
        ESP_LOGI(LT_TAG, "=========================");
        
        reset_dli_data();
        
        last_day = timeinfo->tm_yday;
    }
}

// Получить текущий DLI
float get_current_dli(void)
{
    return light_data.current_dli;
}

// Получить целевой DLI (из настроек)
float get_dli_target(void)
{
    system_settings_t *settings = get_settings();
    return settings->light.dli_target;
}

// Задача управления освещением
void light_control_task(void *pvParameters)
{
    ESP_LOGI(LT_TAG, "Light control task started");
    
    init_light_control();
    reset_daily_stats();
    
    while (1) {
        float current_lux = 0;
        
        portENTER_CRITICAL(&sensor_data.mutex);
        if (sensor_data.light_valid) {
            current_lux = sensor_data.light_level;
        }
        portEXIT_CRITICAL(&sensor_data.mutex);
        
        calculate_and_control_dli(current_lux);
        reset_daily_stats();
        
        vTaskDelay(10000 / portTICK_PERIOD_MS);
    }
}