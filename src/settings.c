#include "settings.h"
#include "config.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>

static const char *SETTINGS_TAG = "SETTINGS";
static system_settings_t g_settings;
static const char* NVS_NAMESPACE = "feeder_settings";

// Настройки по умолчанию
static const system_settings_t DEFAULT_SETTINGS = {
    .light = {
        .start_hour = 8,
        .start_minute = 0,
        .end_hour = 20,
        .end_minute = 0,
        .dli_target = 12.0f,
        .light_threshold = 5000,
        .auto_mode = true
    },
    .feeder = {
        .feed_interval_hours = 6,
        .feed_duration_sec = 5,
        .schedule_enabled = false
    },
    .system = {
        .timezone = "Europe/Moscow",
        .ntp_enabled = true,
        .ntp_server = "pool.ntp.org"
    }
};

void init_settings(void)
{
    ESP_LOGI(SETTINGS_TAG, "Initializing settings");
    load_settings();
}

void save_settings(void)
{
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs_handle);
    
    if (err != ESP_OK) {
        ESP_LOGE(SETTINGS_TAG, "Error opening NVS: %s", esp_err_to_name(err));
        return;
    }
    
    // Сохраняем настройки освещения
    nvs_set_i32(nvs_handle, "light_start_h", (int32_t)g_settings.light.start_hour);
    nvs_set_i32(nvs_handle, "light_start_m", (int32_t)g_settings.light.start_minute);
    nvs_set_i32(nvs_handle, "light_end_h", (int32_t)g_settings.light.end_hour);
    nvs_set_i32(nvs_handle, "light_end_m", (int32_t)g_settings.light.end_minute);
    int32_t dli_target_int = (int32_t)(g_settings.light.dli_target * 10);
    nvs_set_i32(nvs_handle, "light_dli_target_int", dli_target_int);
    ESP_LOGI(SETTINGS_TAG, "Saved dli_target: %.1f (as %d)", g_settings.light.dli_target, dli_target_int);
    nvs_set_i32(nvs_handle, "light_threshold", (int32_t)g_settings.light.light_threshold);
    nvs_set_i8(nvs_handle, "light_auto", (int8_t)g_settings.light.auto_mode);
    
    // Сохраняем настройки кормушки
    nvs_set_i32(nvs_handle, "feed_interval", (int32_t)g_settings.feeder.feed_interval_hours);
    nvs_set_i32(nvs_handle, "feed_duration", (int32_t)g_settings.feeder.feed_duration_sec);
    nvs_set_i8(nvs_handle, "feed_enabled", (int8_t)g_settings.feeder.schedule_enabled);
    
    // Сохраняем системные настройки
    nvs_set_str(nvs_handle, "timezone", g_settings.system.timezone);
    nvs_set_i8(nvs_handle, "ntp_enabled", (int8_t)g_settings.system.ntp_enabled);
    nvs_set_str(nvs_handle, "ntp_server", g_settings.system.ntp_server);
    
    nvs_commit(nvs_handle);
    nvs_close(nvs_handle);
    
    ESP_LOGI(SETTINGS_TAG, "Settings saved successfully");
}

void load_settings(void)
{
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs_handle);
    
    if (err != ESP_OK) {
        ESP_LOGW(SETTINGS_TAG, "No saved settings, using defaults");
        g_settings = DEFAULT_SETTINGS;
        return;
    }
    
    // Загружаем настройки освещения
    int32_t temp_val = 0;
    nvs_get_i32(nvs_handle, "light_start_h", &temp_val);
    g_settings.light.start_hour = (int)temp_val;
    
    nvs_get_i32(nvs_handle, "light_start_m", &temp_val);
    g_settings.light.start_minute = (int)temp_val;
    
    nvs_get_i32(nvs_handle, "light_end_h", &temp_val);
    g_settings.light.end_hour = (int)temp_val;
    
    nvs_get_i32(nvs_handle, "light_end_m", &temp_val);
    g_settings.light.end_minute = (int)temp_val;
    
   int32_t dli_target_int = 0;
    err = nvs_get_i32(nvs_handle, "light_dli_target_int", &dli_target_int);
    if (err != ESP_OK) {
        ESP_LOGW(SETTINGS_TAG, "Failed to load dli_target (err=%d), using default: %.1f", err, DEFAULT_SETTINGS.light.dli_target);
        g_settings.light.dli_target = DEFAULT_SETTINGS.light.dli_target;
    } else {
        g_settings.light.dli_target = (float)dli_target_int / 10.0f;
        ESP_LOGI(SETTINGS_TAG, "Loaded dli_target: %.1f (from %d)", g_settings.light.dli_target, dli_target_int);
    }
    
    nvs_get_i32(nvs_handle, "light_threshold", &temp_val);
    g_settings.light.light_threshold = (int)temp_val;
    
    int8_t auto_mode = 0;
    nvs_get_i8(nvs_handle, "light_auto", &auto_mode);
    g_settings.light.auto_mode = (bool)auto_mode;
    
    // Загружаем настройки кормушки
    nvs_get_i32(nvs_handle, "feed_interval", &temp_val);
    g_settings.feeder.feed_interval_hours = (int)temp_val;
    
    nvs_get_i32(nvs_handle, "feed_duration", &temp_val);
    g_settings.feeder.feed_duration_sec = (int)temp_val;
    
    int8_t feed_enabled = 0;
    nvs_get_i8(nvs_handle, "feed_enabled", &feed_enabled);
    g_settings.feeder.schedule_enabled = (bool)feed_enabled;
    
    // Загружаем системные настройки
    size_t str_len = sizeof(g_settings.system.timezone);
    nvs_get_str(nvs_handle, "timezone", g_settings.system.timezone, &str_len);
    
    int8_t ntp_enabled = 0;
    nvs_get_i8(nvs_handle, "ntp_enabled", &ntp_enabled);
    g_settings.system.ntp_enabled = (bool)ntp_enabled;
    
    str_len = sizeof(g_settings.system.ntp_server);
    nvs_get_str(nvs_handle, "ntp_server", g_settings.system.ntp_server, &str_len);
    
    nvs_close(nvs_handle);
    
    ESP_LOGI(SETTINGS_TAG, "Settings loaded successfully");
    ESP_LOGI(SETTINGS_TAG, "Light schedule: %02d:%02d - %02d:%02d, DLI target: %.1f",
             g_settings.light.start_hour, g_settings.light.start_minute,
             g_settings.light.end_hour, g_settings.light.end_minute,
             g_settings.light.dli_target);
}

void reset_to_defaults(void)
{
    g_settings = DEFAULT_SETTINGS;
    save_settings();
    ESP_LOGI(SETTINGS_TAG, "Settings reset to defaults");
}

system_settings_t* get_settings(void)
{
    return &g_settings;
}