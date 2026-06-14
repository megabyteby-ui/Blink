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

// Параметры управления
typedef struct {
    float current_dli;
    float total_dli_today;
    float max_lux_today;
    uint32_t last_calculation;
    // Для усреднения освещенности
    float lux_samples[120];     // 120 * 5 сек = 10 минут
    int sample_index;
    int sample_count;
    float avg_lux_10min;
    // Для минимального времени работы
    uint32_t state_change_time;
    bool min_time_active;
} light_control_data_t;

static light_control_data_t light_data = {
    .current_dli = 0.0,
    .total_dli_today = 0.0,
    .max_lux_today = 0.0,
    .last_calculation = 0,
    .lux_samples = {0},
    .sample_index = 0,
    .sample_count = 0,
    .avg_lux_10min = 0.0,
    .state_change_time = 0,
    .min_time_active = false
};

// Коэффициент для расчета DLI (2.222e-7 для 10-секундного интервала)
const float DLI_FACTOR = 0.0000002222f;
const int MIN_STATE_TIME_SEC = 600;  // Минимальное время состояния 10 минут

// Функция для сброса DLI данных
void reset_dli_data(void)
{
    light_data.current_dli = 0.0;
    light_data.total_dli_today = 0.0;
    light_data.max_lux_today = 0.0;
    ESP_LOGI(LT_TAG, "DLI data reset");
}

static uint32_t get_current_time_seconds(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000ULL);
}

// Обновление средней освещенности за 10 минут
void update_average_light(float lux)
{
    // Добавляем новый семпл
    light_data.lux_samples[light_data.sample_index] = lux;
    light_data.sample_index = (light_data.sample_index + 1) % 120;  // 120 семплов = 10 минут (120 * 5 сек)
    
    if (light_data.sample_count < 120) {
        light_data.sample_count++;
    }
    
    // Рассчитываем среднее
    float sum = 0;
    for (int i = 0; i < light_data.sample_count; i++) {
        sum += light_data.lux_samples[i];
    }
    light_data.avg_lux_10min = sum / light_data.sample_count;
}

// Проверка расписания работы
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

// Получить состояние света (Rele 1)
bool is_light_active(void)
{
    return !rele1_state;
}

// Установить состояние Rele 1
void set_light_active(bool active)
{
    if (active != is_light_active()) {
        uint32_t now = get_current_time_seconds();
        
        // Проверяем минимальное время состояния
        if (light_data.min_time_active && 
            (now - light_data.state_change_time) < MIN_STATE_TIME_SEC) {
            ESP_LOGI(LT_TAG, "Min state time active (%d sec remaining), ignoring state change",
                     MIN_STATE_TIME_SEC - (now - light_data.state_change_time));
            return;
        }
        
        rele1_state = !active;
        gpio_reset_pin(RELE1_PIN);
        gpio_set_direction(RELE1_PIN, GPIO_MODE_OUTPUT);
        gpio_set_level(RELE1_PIN, rele1_state ? 1 : 0);
        
        // Запоминаем время изменения состояния
        light_data.state_change_time = now;
        light_data.min_time_active = true;
        
        system_settings_t *settings = get_settings();
        ESP_LOGI(LT_TAG, "💡 Light %s - Lux: %.0f, Avg10min: %.0f, DLI: %.2f/%.1f", 
                 active ? "ON" : "OFF", 
                 sensor_data.light_level,
                 light_data.avg_lux_10min,
                 light_data.current_dli, 
                 settings->light.dli_target);
    }
}

// Расчет DLI и управление реле
void calculate_and_control_dli(float lux)
{
    system_settings_t *settings = get_settings();
    
    // Обновляем среднюю освещенность
    update_average_light(lux);
    
    // Получаем текущее время для отладки
    time_t now_time = time(NULL);
    struct tm *timeinfo = localtime(&now_time);
    ESP_LOGI(LT_TAG, "=== CONTROL LOOP ===");
    ESP_LOGI(LT_TAG, "Current time: %02d:%02d:%02d", 
             timeinfo->tm_hour, timeinfo->tm_min, timeinfo->tm_sec);
    ESP_LOGI(LT_TAG, "Auto mode: %s", settings->light.auto_mode ? "ON" : "OFF");
    ESP_LOGI(LT_TAG, "Lux: %.0f, Avg10min: %.0f, Threshold: %d", 
             lux, light_data.avg_lux_10min, settings->light.light_threshold);
    ESP_LOGI(LT_TAG, "Current DLI: %.2f, Target DLI: %.1f", 
             light_data.current_dli, settings->light.dli_target);
    
    // Если автоматический режим выключен - не управляем
    if (!settings->light.auto_mode) {
        ESP_LOGI(LT_TAG, "Auto mode OFF, exiting");
        return;
    }
    
    uint32_t now_sec = get_current_time_seconds();
    bool in_schedule = check_light_schedule();
    bool should_be_active = is_light_active(); // По умолчанию оставляем текущее состояние
    
    ESP_LOGI(LT_TAG, "In schedule: %s", in_schedule ? "YES" : "NO");
    
    // Обновляем DLI каждые 10 секунд
    if (now_sec - light_data.last_calculation >= 10) {
        float dli_increment = lux * DLI_FACTOR;
        light_data.current_dli += dli_increment;
        light_data.total_dli_today += dli_increment;
        light_data.last_calculation = now_sec;
        ESP_LOGI(LT_TAG, "DLI increment: %.6f, New DLI: %.3f", dli_increment, light_data.current_dli);
        
        if (lux > light_data.max_lux_today) {
            light_data.max_lux_today = lux;
        }
    }
    
    if (in_schedule) {
        // Приоритет 1: DLI достигнут - выключаем
        if (light_data.current_dli >= settings->light.dli_target) {
            should_be_active = false;
            ESP_LOGI(LT_TAG, "DLI reached (%.2f >= %.1f), OFF", 
                     light_data.current_dli, settings->light.dli_target);
        }
        // Приоритет 2: нужно включить? (по текущей освещенности)
        else if (!is_light_active() && lux < settings->light.light_threshold) {
            should_be_active = true;
            ESP_LOGI(LT_TAG, "LOW LUX! Lux=%.0f < %d, DLI=%.2f/%.1f -> TURN ON", 
                     lux, settings->light.light_threshold,
                     light_data.current_dli, settings->light.dli_target);
        }
        // Приоритет 3: нужно выключить? (по средней освещенности за 10 минут)
        else if (is_light_active() && light_data.avg_lux_10min >= settings->light.light_threshold) {
            should_be_active = false;
            ESP_LOGI(LT_TAG, "AVG LUX HIGH! Avg10min=%.0f >= %d, DLI=%.2f/%.1f -> TURN OFF", 
                     light_data.avg_lux_10min, settings->light.light_threshold,
                     light_data.current_dli, settings->light.dli_target);
        }
        else {
            // Сохраняем текущее состояние
            ESP_LOGI(LT_TAG, "No change, keeping %s", is_light_active() ? "ON" : "OFF");
        }
    } else {
        should_be_active = false;
        ESP_LOGI(LT_TAG, "Outside schedule (%02d:%02d - %02d:%02d), OFF",
                 settings->light.start_hour, settings->light.start_minute,
                 settings->light.end_hour, settings->light.end_minute);
    }
    
    ESP_LOGI(LT_TAG, "Setting light to: %s", should_be_active ? "ON" : "OFF");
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
        ESP_LOGI(LT_TAG, "=========================");
        
        // Сбрасываем статистику нового дня
        light_data.current_dli = 0.0;
        light_data.total_dli_today = 0.0;
        light_data.max_lux_today = 0.0;
        light_data.last_calculation = get_current_time_seconds();
        light_data.sample_count = 0;
        light_data.sample_index = 0;
        memset(light_data.lux_samples, 0, sizeof(light_data.lux_samples));
        light_data.avg_lux_10min = 0.0;
        light_data.min_time_active = false;
        
        last_day = timeinfo->tm_yday;
    }
}

// Получить текущий DLI
float get_current_dli(void)
{
    return light_data.current_dli;
}

// Получить целевой DLI
float get_dli_target(void)
{
    system_settings_t *settings = get_settings();
    return settings->light.dli_target;
}

// Задача управления освещением
void light_control_task(void *pvParameters)
{
    ESP_LOGI(LT_TAG, "Light control task started");
    
    // Ждем загрузки настроек из SPIFFS
    ESP_LOGI(LT_TAG, "Waiting for settings to load...");
    vTaskDelay(5000 / portTICK_PERIOD_MS);
    
    // Ждем инициализации датчика
    vTaskDelay(2000 / portTICK_PERIOD_MS);
    
    // Синхронизация времени
    reset_daily_stats();
    
    ESP_LOGI(LT_TAG, "Starting main control loop (check every 5 seconds)");
    
    while (1) {
        float current_lux = 0;
        
        portENTER_CRITICAL(&sensor_data.mutex);
        if (sensor_data.light_valid) {
            current_lux = sensor_data.light_level;
        }
        portEXIT_CRITICAL(&sensor_data.mutex);
        
        calculate_and_control_dli(current_lux);
        reset_daily_stats();
        
        vTaskDelay(5000 / portTICK_PERIOD_MS);
    }
}