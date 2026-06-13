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
} light_control_data_t;

static light_control_data_t light_data = {
    .current_dli = 0.0,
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
    light_data.max_lux_today = 0.0;
    ESP_LOGI(LT_TAG, "DLI data reset");
}

static uint32_t get_current_time_seconds(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000ULL);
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
    return !rele1_state;  // true - реле включено (свет горит)
}

// Установить состояние Rele 1
void set_light_active(bool active)
{
    if (active != is_light_active()) {
        rele1_state = !active;
        gpio_reset_pin(RELE1_PIN);
        gpio_set_direction(RELE1_PIN, GPIO_MODE_OUTPUT);
        gpio_set_level(RELE1_PIN, rele1_state ? 1 : 0);

        system_settings_t *settings = get_settings();
        ESP_LOGI(LT_TAG, "💡 Light %s - Lux: %.0f, DLI: %.2f/%.1f", 
                 active ? "ON" : "OFF", 
                 sensor_data.light_level,
                 light_data.current_dli, 
                 settings->light.dli_target);
    }
}

// Расчет DLI и управление реле
void calculate_and_control_dli(float lux)
{
    system_settings_t *settings = get_settings();
    
    // Получаем текущее время для отладки
    time_t now_time = time(NULL);
    struct tm *timeinfo = localtime(&now_time);
    ESP_LOGI(LT_TAG, "=== CONTROL LOOP ===");
    ESP_LOGI(LT_TAG, "Current time: %02d:%02d:%02d", 
             timeinfo->tm_hour, timeinfo->tm_min, timeinfo->tm_sec);
    ESP_LOGI(LT_TAG, "Auto mode: %s", settings->light.auto_mode ? "ON" : "OFF");
    ESP_LOGI(LT_TAG, "Lux: %.0f, Threshold: %d", lux, settings->light.light_threshold);
    ESP_LOGI(LT_TAG, "Current DLI: %.2f, Target DLI: %.1f", light_data.current_dli, settings->light.dli_target);
    
    // Если автоматический режим выключен - не управляем
    if (!settings->light.auto_mode) {
        ESP_LOGI(LT_TAG, "Auto mode OFF, exiting");
        return;
    }
    
    uint32_t now_sec = get_current_time_seconds();
    bool in_schedule = check_light_schedule();
    bool should_be_active = false;
    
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
    
    // Логика управления
    if (in_schedule) {
        if (light_data.current_dli >= settings->light.dli_target) {
            should_be_active = false;
            ESP_LOGI(LT_TAG, "DLI reached (%.2f >= %.1f), OFF", 
                     light_data.current_dli, settings->light.dli_target);
        } else {
            if (lux < settings->light.light_threshold) {
                should_be_active = true;
                ESP_LOGI(LT_TAG, "LOW LUX! Lux=%.0f < %d, DLI=%.2f/%.1f -> TURN ON", 
                         lux, settings->light.light_threshold,
                         light_data.current_dli, settings->light.dli_target);
            } else {
                should_be_active = false;
                ESP_LOGI(LT_TAG, "Light sufficient: %.0f lux, DLI: %.2f/%.1f, OFF", 
                         lux, light_data.current_dli, settings->light.dli_target);
            }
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
    float target = settings->light.dli_target;
    ESP_LOGD(LT_TAG, "get_dli_target returning: %.1f", target);
    return target;
}

// Задача управления освещением
void light_control_task(void *pvParameters)
{
    ESP_LOGI(LT_TAG, "Light control task started");
    
    // Ждем загрузки настроек из SPIFFS (5 секунд)
    ESP_LOGI(LT_TAG, "Waiting for settings to load...");
    vTaskDelay(5000 / portTICK_PERIOD_MS);
    
    // Ждем инициализации датчика
    vTaskDelay(2000 / portTICK_PERIOD_MS);
    
    // Синхронизация времени
    reset_daily_stats();
    
    ESP_LOGI(LT_TAG, "Starting main control loop");
    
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