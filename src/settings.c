#include "settings.h"
#include "config.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static const char *SETTINGS_TAG = "SETTINGS";
static const char *CONFIG_PATH = "/spiffs/config.json";
static system_settings_t g_settings;
static bool settings_dirty = false;  // Флаг, что настройки нужно сохранить

// Настройки по умолчанию
static const system_settings_t DEFAULT_SETTINGS = {
    .light = {
        .start_hour = 8,
        .start_minute = 0,
        .end_hour = 20,
        .end_minute = 0,
        .dli_target = 20.0f,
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

// Отметить, что настройки изменились
void mark_settings_dirty(void)
{
    settings_dirty = true;
    ESP_LOGI(SETTINGS_TAG, "Settings marked as dirty");
}

// Реальная запись в файл
static void write_settings_to_file(void)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        ESP_LOGE(SETTINGS_TAG, "Failed to create JSON object");
        return;
    }
    
    // Настройки освещения
    cJSON *light = cJSON_CreateObject();
    char time_str[6];
    snprintf(time_str, sizeof(time_str), "%02d:%02d", g_settings.light.start_hour, g_settings.light.start_minute);
    cJSON_AddStringToObject(light, "start_time", time_str);
    snprintf(time_str, sizeof(time_str), "%02d:%02d", g_settings.light.end_hour, g_settings.light.end_minute);
    cJSON_AddStringToObject(light, "end_time", time_str);
    cJSON_AddNumberToObject(light, "dli_target", g_settings.light.dli_target);
    cJSON_AddNumberToObject(light, "light_threshold", g_settings.light.light_threshold);
    cJSON_AddBoolToObject(light, "auto_mode", g_settings.light.auto_mode);
    cJSON_AddItemToObject(root, "light", light);
    
    // Настройки кормушки
    cJSON *feeder = cJSON_CreateObject();
    cJSON_AddBoolToObject(feeder, "schedule_enabled", g_settings.feeder.schedule_enabled);
    cJSON_AddNumberToObject(feeder, "feed_interval", g_settings.feeder.feed_interval_hours);
    cJSON_AddNumberToObject(feeder, "feed_duration", g_settings.feeder.feed_duration_sec);
    cJSON_AddItemToObject(root, "feeder", feeder);
    
    // Системные настройки
    cJSON *system = cJSON_CreateObject();
    cJSON_AddBoolToObject(system, "ntp_enabled", g_settings.system.ntp_enabled);
    cJSON_AddStringToObject(system, "ntp_server", g_settings.system.ntp_server);
    cJSON_AddStringToObject(system, "timezone", g_settings.system.timezone);
    cJSON_AddItemToObject(root, "system", system);
    
    char *json_str = cJSON_Print(root);
    if (json_str) {
        FILE *f = fopen(CONFIG_PATH, "w");
        if (f) {
            fprintf(f, "%s", json_str);
            fclose(f);
            ESP_LOGI(SETTINGS_TAG, "Settings saved to %s", CONFIG_PATH);
        } else {
            ESP_LOGE(SETTINGS_TAG, "Failed to open file for writing: %s", CONFIG_PATH);
        }
        cJSON_free(json_str);
    }
    
    cJSON_Delete(root);
}

// Сохранить настройки (с отложенной записью)
void save_settings(void)
{
    mark_settings_dirty();
}

// Принудительная запись настроек
void flush_settings(void)
{
    if (settings_dirty) {
        write_settings_to_file();
        settings_dirty = false;
    }
}

// Загрузить настройки из JSON файла
void load_settings(void)
{
    ESP_LOGI(SETTINGS_TAG, "Loading settings from %s", CONFIG_PATH);
    
    struct stat st;
    if (stat(CONFIG_PATH, &st) != 0) {
        ESP_LOGW(SETTINGS_TAG, "Config file not found, using defaults and creating file");
        g_settings = DEFAULT_SETTINGS;
        write_settings_to_file();
        return;
    }
    
    FILE *f = fopen(CONFIG_PATH, "r");
    if (!f) {
        ESP_LOGE(SETTINGS_TAG, "Failed to open config file");
        g_settings = DEFAULT_SETTINGS;
        return;
    }
    
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    char *json_str = malloc(file_size + 1);
    if (!json_str) {
        ESP_LOGE(SETTINGS_TAG, "Failed to allocate memory");
        fclose(f);
        g_settings = DEFAULT_SETTINGS;
        return;
    }
    
    fread(json_str, 1, file_size, f);
    json_str[file_size] = '\0';
    fclose(f);
    
    cJSON *root = cJSON_Parse(json_str);
    free(json_str);
    
    if (!root) {
        ESP_LOGE(SETTINGS_TAG, "Failed to parse JSON, using defaults");
        g_settings = DEFAULT_SETTINGS;
        return;
    }
    
    // Парсим настройки освещения
    cJSON *light = cJSON_GetObjectItem(root, "light");
    if (light) {
        char time_str[6];
        cJSON *start_time = cJSON_GetObjectItem(light, "start_time");
        if (start_time && cJSON_IsString(start_time)) {
            strncpy(time_str, start_time->valuestring, sizeof(time_str) - 1);
            time_str[sizeof(time_str) - 1] = '\0';
            sscanf(time_str, "%d:%d", &g_settings.light.start_hour, &g_settings.light.start_minute);
        }
        
        cJSON *end_time = cJSON_GetObjectItem(light, "end_time");
        if (end_time && cJSON_IsString(end_time)) {
            strncpy(time_str, end_time->valuestring, sizeof(time_str) - 1);
            time_str[sizeof(time_str) - 1] = '\0';
            sscanf(time_str, "%d:%d", &g_settings.light.end_hour, &g_settings.light.end_minute);
        }
        
        cJSON *dli_target = cJSON_GetObjectItem(light, "dli_target");
        if (dli_target && cJSON_IsNumber(dli_target)) {
            g_settings.light.dli_target = (float)dli_target->valuedouble;
        }
        
        cJSON *light_threshold = cJSON_GetObjectItem(light, "light_threshold");
        if (light_threshold && cJSON_IsNumber(light_threshold)) {
            g_settings.light.light_threshold = light_threshold->valueint;
        }
        
        cJSON *auto_mode = cJSON_GetObjectItem(light, "auto_mode");
        if (auto_mode && cJSON_IsBool(auto_mode)) {
            g_settings.light.auto_mode = cJSON_IsTrue(auto_mode);
        }
    }
    
    // Парсим настройки кормушки
    cJSON *feeder = cJSON_GetObjectItem(root, "feeder");
    if (feeder) {
        cJSON *schedule_enabled = cJSON_GetObjectItem(feeder, "schedule_enabled");
        if (schedule_enabled && cJSON_IsBool(schedule_enabled)) {
            g_settings.feeder.schedule_enabled = cJSON_IsTrue(schedule_enabled);
        }
        
        cJSON *feed_interval = cJSON_GetObjectItem(feeder, "feed_interval");
        if (feed_interval && cJSON_IsNumber(feed_interval)) {
            g_settings.feeder.feed_interval_hours = feed_interval->valueint;
        }
        
        cJSON *feed_duration = cJSON_GetObjectItem(feeder, "feed_duration");
        if (feed_duration && cJSON_IsNumber(feed_duration)) {
            g_settings.feeder.feed_duration_sec = feed_duration->valueint;
        }
    }
    
    // Парсим системные настройки
    cJSON *system = cJSON_GetObjectItem(root, "system");
    if (system) {
        cJSON *ntp_enabled = cJSON_GetObjectItem(system, "ntp_enabled");
        if (ntp_enabled && cJSON_IsBool(ntp_enabled)) {
            g_settings.system.ntp_enabled = cJSON_IsTrue(ntp_enabled);
        }
        
        cJSON *ntp_server = cJSON_GetObjectItem(system, "ntp_server");
        if (ntp_server && cJSON_IsString(ntp_server)) {
            strncpy(g_settings.system.ntp_server, ntp_server->valuestring, sizeof(g_settings.system.ntp_server) - 1);
            g_settings.system.ntp_server[sizeof(g_settings.system.ntp_server) - 1] = '\0';
        }
        
        cJSON *timezone = cJSON_GetObjectItem(system, "timezone");
        if (timezone && cJSON_IsString(timezone)) {
            strncpy(g_settings.system.timezone, timezone->valuestring, sizeof(g_settings.system.timezone) - 1);
            g_settings.system.timezone[sizeof(g_settings.system.timezone) - 1] = '\0';
        }
    }
    
    cJSON_Delete(root);
    
    ESP_LOGI(SETTINGS_TAG, "Settings loaded successfully");
    ESP_LOGI(SETTINGS_TAG, "Light schedule: %02d:%02d - %02d:%02d, DLI target: %.1f",
             g_settings.light.start_hour, g_settings.light.start_minute,
             g_settings.light.end_hour, g_settings.light.end_minute,
             g_settings.light.dli_target);
    
    settings_dirty = false;
}

void init_settings(void)
{
    ESP_LOGI(SETTINGS_TAG, "Initializing settings");
    load_settings();
}

void reset_to_defaults(void)
{
    g_settings = DEFAULT_SETTINGS;
    write_settings_to_file();
    ESP_LOGI(SETTINGS_TAG, "Settings reset to defaults");
}

system_settings_t* get_settings(void)
{
    return &g_settings;
}