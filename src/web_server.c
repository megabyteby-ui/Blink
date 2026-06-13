#include "web_server.h"
#include "sensor_manager.h"
#include "config.h"
#include "ota_manager.h" 
#include "light_control.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_spiffs.h"
#include "mdns.h"
#include "driver/gpio.h"
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <dirent.h>    
#include <sys/types.h> 
#include "settings.h"
#include "cJSON.h" 

// Состояние реле
bool rele1_state = true;  // true - выключено, false - включено
bool rele2_state = true;

// Запасная HTML страница (если SPIFFS не загружена)
static const char *FALLBACK_HTML = 
"<!DOCTYPE html>"
"<html>"
"<head>"
"    <meta charset='UTF-8'>"
"    <meta name='viewport' content='width=device-width, initial-scale=1.0'>"
"    <title>Feeder Control</title>"
"    <style>"
"        body { font-family: Arial, sans-serif; background: #1e1f1c; color: #f8f8f2; padding: 20px; text-align: center; }"
"        h1 { color: #a6e22e; }"
"        .info { background: #272822; padding: 20px; border-radius: 10px; margin: 20px 0; }"
"        .value { font-size: 32px; color: #a6e22e; }"
"        button { padding: 15px 30px; font-size: 16px; margin: 5px; border: none; border-radius: 25px; cursor: pointer; }"
"        .btn-on { background: #a6e22e; color: #1e1f1c; }"
"        .btn-off { background: #f92672; color: #f8f8f2; }"
"    </style>"
"</head>"
"<body>"
"    <h1>🍓 Feeder Control</h1>"
"    <div class='info'>"
"        <p>🌡️ Temperature: <span class='value' id='temp'>--</span>°C</p>"
"        <p>💧 Humidity: <span class='value' id='hum'>--</span>%</p>"
"        <p>💡 Light: <span class='value' id='light'>--</span> lux</p>"
"        <p>☁️ Cloud: <span class='value' id='cloud'>--</span>%</p>"
"    </div>"
"    <button class='btn-on' onclick='fetch(\"/feed?steps=100\")'>Toggle Rele 1</button>"
"    <button class='btn-off' onclick='fetch(\"/feed?steps=10\")'>Toggle Rele 2</button>"
"    <div class='nav' style='text-align: center; margin-top: 20px;'>"
"        <a href='/control.html' style='color: #66d9ef; margin: 0 10px;'>⚙️ Settings</a>"
"        <a href='/ota' style='color: #66d9ef; margin: 0 10px;'>📦 OTA Update</a>"
"    </div>"
"    <script>"
"        setInterval(() => {"
"            fetch('/api/sensor_data')"
"                .then(r => r.json())"
"                .then(d => {"
"                    document.getElementById('temp').textContent = d.temperature.toFixed(1);"
"                    document.getElementById('hum').textContent = d.humidity.toFixed(1);"
"                    document.getElementById('light').textContent = d.light.toFixed(1);"
"                    document.getElementById('cloud').textContent = d.cloud_cover;"
"                });"
"        }, 3000);"
"    </script>"
"</body>"
"</html>";

// Обработчик для статических файлов из SPIFFS
esp_err_t static_file_handler(httpd_req_t *req)
{
    char filepath[256];
    
    ESP_LOGI(TAG, "Static file request: %s", req->uri);
    
    // Определяем какой файл запрошен
    if (strcmp(req->uri, "/") == 0 || strcmp(req->uri, "/index.html") == 0) {
        snprintf(filepath, sizeof(filepath), "/spiffs/index.html");
    } else if (strcmp(req->uri, "/control.html") == 0) {
        snprintf(filepath, sizeof(filepath), "/spiffs/control.html");
    } else {
        // Неизвестный файл
        httpd_resp_set_status(req, "404 Not Found");
        httpd_resp_send(req, "File not found", strlen("File not found"));
        return ESP_FAIL;
    }
    
    struct stat st;
    if (stat(filepath, &st) == 0) {
        FILE* fd = fopen(filepath, "r");
        if (fd) {
            fseek(fd, 0, SEEK_END);
            long file_size = ftell(fd);
            fseek(fd, 0, SEEK_SET);

            char *file_content = malloc(file_size + 1);
            if (file_content) {
                size_t bytes_read = fread(file_content, 1, file_size, fd);
                file_content[bytes_read] = '\0';
                fclose(fd);

                httpd_resp_set_type(req, "text/html; charset=utf-8");
                httpd_resp_send(req, file_content, bytes_read);
                free(file_content);
                return ESP_OK;
            }
            fclose(fd);
        }
    }
    
    // Если index.html не найден, отдаем fallback страницу
    if (strcmp(req->uri, "/") == 0 || strcmp(req->uri, "/index.html") == 0) {
        ESP_LOGW(TAG, "SPIFFS index.html not found, using fallback page");
        httpd_resp_set_type(req, "text/html; charset=utf-8");
        httpd_resp_send(req, FALLBACK_HTML, strlen(FALLBACK_HTML));
        return ESP_OK;
    }
    
    httpd_resp_set_status(req, "404 Not Found");
    httpd_resp_send(req, "File not found", strlen("File not found"));
    return ESP_FAIL;
}

// Обработчик команд управления
esp_err_t feed_handler(httpd_req_t *req)
{
    char query[128];
    char value[32];

    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        ESP_LOGI(TAG, "URL Query: %s", query);

        if (httpd_query_key_value(query, "steps", value, sizeof(value)) == ESP_OK) {
            ESP_LOGI(TAG, "Steps Parameter Value: %s", value);
            int steps = atoi(value);
            ESP_LOGI(TAG, "Steps as Integer: %d", steps);
            
            switch (steps) {
               case 100:
                gpio_reset_pin(RELE1_PIN);
                gpio_set_direction(RELE1_PIN, GPIO_MODE_OUTPUT);
                rele1_state = !rele1_state;
                gpio_set_level(RELE1_PIN, rele1_state ? 1 : 0);
                ESP_LOGI(TAG, "RELE1 state: %s", rele1_state ? "OFF" : "ON");
                break;
                    
                case 10:
                    gpio_reset_pin(RELE2_PIN);
                    gpio_set_direction(RELE2_PIN, GPIO_MODE_OUTPUT);
                    rele2_state = !rele2_state;
                    gpio_set_level(RELE2_PIN, rele2_state ? 1 : 0);
                    ESP_LOGI(TAG, "RELE2 state: %s", rele2_state ? "OFF" : "ON");
                    break;
                    
                default:
                    ESP_LOGW(TAG, "Unknown command: %d", steps);
                    break;
            }
        } else {
            ESP_LOGW(TAG, "Parameter 'steps' not found");
        }
    } else {
        ESP_LOGI(TAG, "No URL query found");
    }
    
    const char *resp_str = "OK";
    httpd_resp_send(req, resp_str, strlen(resp_str));
    return ESP_OK;
}

// Проверить что лежит в ФС
esp_err_t list_files_handler(httpd_req_t *req)
{
    char response[1024] = "Files in SPIFFS:\n";
    
    DIR *dir = opendir("/spiffs");
    if (dir != NULL) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            strcat(response, " - ");
            strcat(response, ent->d_name);
            strcat(response, "\n");
        }
        closedir(dir);
    } else {
        strcat(response, "Failed to open directory\n");
    }
    
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, response, strlen(response));
    return ESP_OK;
}

// Обработчик данных с датчиков
esp_err_t sensor_data_handler(httpd_req_t *req)
{
    char json_response[384];
    
    portENTER_CRITICAL(&sensor_data.mutex);
    int valid = sensor_data.data_valid;
    float temp = sensor_data.temperature;
    float hum = sensor_data.humidity;
    int cloud = sensor_data.cloud_cover;
    float light = sensor_data.light_level;
    int light_valid = sensor_data.light_valid;
    portEXIT_CRITICAL(&sensor_data.mutex);
    
    snprintf(json_response, sizeof(json_response),
             "{\"temperature\": %.1f, \"humidity\": %.1f, \"cloud_cover\": %d, \"light\": %.1f, \"light_valid\": %s, \"valid\": %s}",
             temp, hum, cloud, light, light_valid ? "true" : "false", valid ? "true" : "false");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_response, strlen(json_response));
    return ESP_OK;
}

// Обработчик для получения настроек
esp_err_t settings_get_handler(httpd_req_t *req)
{
    system_settings_t *settings = get_settings();
    char json_response[1024];
    
    snprintf(json_response, sizeof(json_response),
             "{\"light\":{"
             "\"start_time\":\"%02d:%02d\","
             "\"end_time\":\"%02d:%02d\","
             "\"dli_target\":%.1f,"
             "\"light_threshold\":%d,"
             "\"auto_mode\":%s"
             "},\"feeder\":{"
             "\"schedule_enabled\":%s,"
             "\"feed_interval\":%d,"
             "\"feed_duration\":%d"
             "},\"system\":{"
             "\"ntp_enabled\":%s,"
             "\"ntp_server\":\"%s\","
             "\"timezone\":\"%s\""
             "}}",
             settings->light.start_hour, settings->light.start_minute,
             settings->light.end_hour, settings->light.end_minute,
             settings->light.dli_target,
             settings->light.light_threshold,
             settings->light.auto_mode ? "true" : "false",
             settings->feeder.schedule_enabled ? "true" : "false",
             settings->feeder.feed_interval_hours,
             settings->feeder.feed_duration_sec,
             settings->system.ntp_enabled ? "true" : "false",
             settings->system.ntp_server,
             settings->system.timezone);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_response, strlen(json_response));
    return ESP_OK;
}

// Обработчик для сохранения настроек
esp_err_t settings_post_handler(httpd_req_t *req)
{
    char buffer[1024];
    int ret = httpd_req_recv(req, buffer, sizeof(buffer) - 1);
    
    if (ret <= 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    buffer[ret] = '\0';
    
    cJSON *json = cJSON_Parse(buffer);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }
    
    system_settings_t *settings = get_settings();
    
    // Парсинг настроек освещения
    cJSON *light = cJSON_GetObjectItem(json, "light");
    if (light) {
        char time_str[6];
        cJSON *start_time = cJSON_GetObjectItem(light, "start_time");
        if (start_time && cJSON_IsString(start_time)) {
            strncpy(time_str, start_time->valuestring, sizeof(time_str) - 1);
            time_str[sizeof(time_str) - 1] = '\0';
            sscanf(time_str, "%d:%d", &settings->light.start_hour, &settings->light.start_minute);
        }
        
        cJSON *end_time = cJSON_GetObjectItem(light, "end_time");
        if (end_time && cJSON_IsString(end_time)) {
            strncpy(time_str, end_time->valuestring, sizeof(time_str) - 1);
            time_str[sizeof(time_str) - 1] = '\0';
            sscanf(time_str, "%d:%d", &settings->light.end_hour, &settings->light.end_minute);
        }
        
        cJSON *dli_target = cJSON_GetObjectItem(light, "dli_target");
        if (dli_target && cJSON_IsNumber(dli_target)) {
            settings->light.dli_target = (float)dli_target->valuedouble;
            ESP_LOGI(TAG, "Set dli_target to: %.1f", settings->light.dli_target);
        }
        
        cJSON *light_threshold = cJSON_GetObjectItem(light, "light_threshold");
        if (light_threshold && cJSON_IsNumber(light_threshold)) {
            settings->light.light_threshold = light_threshold->valueint;
        }
        
        cJSON *auto_mode = cJSON_GetObjectItem(light, "auto_mode");
        if (auto_mode && cJSON_IsBool(auto_mode)) {
            settings->light.auto_mode = cJSON_IsTrue(auto_mode);
        }
    }
    
    // Парсинг настроек кормушки
    cJSON *feeder = cJSON_GetObjectItem(json, "feeder");
    if (feeder) {
        cJSON *schedule_enabled = cJSON_GetObjectItem(feeder, "schedule_enabled");
        if (schedule_enabled && cJSON_IsBool(schedule_enabled)) {
            settings->feeder.schedule_enabled = cJSON_IsTrue(schedule_enabled);
        }
        
        cJSON *feed_interval = cJSON_GetObjectItem(feeder, "feed_interval");
        if (feed_interval && cJSON_IsNumber(feed_interval)) {
            settings->feeder.feed_interval_hours = feed_interval->valueint;
        }
        
        cJSON *feed_duration = cJSON_GetObjectItem(feeder, "feed_duration");
        if (feed_duration && cJSON_IsNumber(feed_duration)) {
            settings->feeder.feed_duration_sec = feed_duration->valueint;
        }
    }
    
    // Парсинг системных настроек
    cJSON *system = cJSON_GetObjectItem(json, "system");
    if (system) {
        cJSON *ntp_enabled = cJSON_GetObjectItem(system, "ntp_enabled");
        if (ntp_enabled && cJSON_IsBool(ntp_enabled)) {
            settings->system.ntp_enabled = cJSON_IsTrue(ntp_enabled);
        }
        
        cJSON *ntp_server = cJSON_GetObjectItem(system, "ntp_server");
        if (ntp_server && cJSON_IsString(ntp_server)) {
            strncpy(settings->system.ntp_server, ntp_server->valuestring, sizeof(settings->system.ntp_server) - 1);
            settings->system.ntp_server[sizeof(settings->system.ntp_server) - 1] = '\0';
        }
        
        cJSON *timezone = cJSON_GetObjectItem(system, "timezone");
        if (timezone && cJSON_IsString(timezone)) {
            strncpy(settings->system.timezone, timezone->valuestring, sizeof(settings->system.timezone) - 1);
            settings->system.timezone[sizeof(settings->system.timezone) - 1] = '\0';
        }
    }
    
    cJSON_Delete(json);
    mark_settings_dirty();
    httpd_resp_sendstr(req, "OK");

    // Выводим новые настройки в лог
    ESP_LOGI(TAG, "New settings applied:");
    ESP_LOGI(TAG, "  Schedule: %02d:%02d - %02d:%02d", 
             settings->light.start_hour, settings->light.start_minute,
             settings->light.end_hour, settings->light.end_minute);
    ESP_LOGI(TAG, "  DLI target: %.1f", settings->light.dli_target);
    
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

// Обработка состояния реле 1 и 2
esp_err_t rele_state_handler(httpd_req_t *req)
{
    char json_response[128];
    
    snprintf(json_response, sizeof(json_response),
             "{\"rele1\": %s, \"rele2\": %s}",
             rele1_state ? "false" : "true",
             rele2_state ? "false" : "true");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_response, strlen(json_response));
    return ESP_OK;
}

// Обработчик для получения DLI данных
esp_err_t dli_data_handler(httpd_req_t *req)
{
    char json_response[256];
    
    float current_dli = get_current_dli();
    float target_dli = get_dli_target();
    float progress = (current_dli / target_dli) * 100;
    
    if (progress > 100) progress = 100;
    
    snprintf(json_response, sizeof(json_response),
             "{\"current_dli\": %.2f, \"target_dli\": %.1f, \"progress\": %.1f, \"light_active\": %s}",
             current_dli,
             target_dli,
             progress,
             is_light_active() ? "true" : "false");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_response, strlen(json_response));
    return ESP_OK;
}

// Обработчик для принудительного обновления DLI (сброс)
esp_err_t dli_reset_handler(httpd_req_t *req)
{
    reset_dli_data();
    
    ESP_LOGI(TAG, "DLI manually reset via API");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\": \"ok\"}");
    return ESP_OK;
}

// Обработчик сброса настроек
esp_err_t settings_reset_handler(httpd_req_t *req)
{
    reset_to_defaults();
    ESP_LOGI(TAG, "Settings reset to defaults");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\": \"ok\"}");
    return ESP_OK;
}

// Инициализация SPIFFS
static esp_err_t init_spiffs(void)
{
    ESP_LOGI(TAG, "Initializing SPIFFS");
    
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = NULL,
        .max_files = 10,
        .format_if_mount_failed = true
    };
    
    esp_err_t ret = esp_vfs_spiffs_register(&conf);
    
    if (ret != ESP_OK) {
        if (ret == ESP_FAIL) {
            ESP_LOGE(TAG, "Failed to mount or format filesystem");
        } else if (ret == ESP_ERR_NOT_FOUND) {
            ESP_LOGE(TAG, "Failed to find SPIFFS partition");
        } else {
            ESP_LOGE(TAG, "Failed to initialize SPIFFS (%s)", esp_err_to_name(ret));
        }
        return ret;
    }
    
    size_t total = 0, used = 0;
    ret = esp_spiffs_info(NULL, &total, &used);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "SPIFFS partition size: total: %d, used: %d", total, used);
        
        // Выводим список файлов в SPIFFS
        DIR *dir = opendir("/spiffs");
        if (dir != NULL) {
            struct dirent *ent;
            ESP_LOGI(TAG, "=== SPIFFS files ===");
            while ((ent = readdir(dir)) != NULL) {
                ESP_LOGI(TAG, "  - %s", ent->d_name);
            }
            closedir(dir);
        } else {
            ESP_LOGW(TAG, "Failed to open SPIFFS directory");
        }
    }
    
    // Инициализируем настройки после успешного монтирования SPIFFS
    init_settings();
    
    return ESP_OK;
}

// Запуск веб-сервера
httpd_handle_t start_webserver(void)
{
    ESP_LOGI(TAG, "Starting web server...");
    
    if (init_spiffs() != ESP_OK) {
        ESP_LOGW(TAG, "SPIFFS not available, using fallback HTML");
    }
    
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 20;
    config.lru_purge_enable = true;
    config.stack_size = 8192;
    config.task_priority = 5;
    config.server_port = 80;
    
    ESP_LOGI(TAG, "HTTP config: port=%d, stack=%d, priority=%d", 
             config.server_port, config.stack_size, config.task_priority);

    httpd_handle_t server = NULL;
    esp_err_t ret = httpd_start(&server, &config);
    
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start web server: %s", esp_err_to_name(ret));
        return NULL;
    }
    
    ESP_LOGI(TAG, "Web server started successfully");
    
    // Регистрация API обработчиков
    httpd_uri_t dli_reset_uri = {
        .uri = "/api/dli/reset",
        .method = HTTP_POST,
        .handler = dli_reset_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &dli_reset_uri);

    httpd_uri_t feed_uri = {
        .uri = "/feed",
        .method = HTTP_GET,
        .handler = feed_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &feed_uri);

    httpd_uri_t sensor_uri = {
        .uri = "/api/sensor_data",
        .method = HTTP_GET,
        .handler = sensor_data_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &sensor_uri);

    httpd_uri_t rele_state_uri = {
        .uri = "/api/rele_state",
        .method = HTTP_GET,
        .handler = rele_state_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &rele_state_uri);
    
    httpd_uri_t settings_get_uri = {
        .uri = "/api/settings",
        .method = HTTP_GET,
        .handler = settings_get_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &settings_get_uri);
    
    httpd_uri_t settings_post_uri = {
        .uri = "/api/settings",
        .method = HTTP_POST,
        .handler = settings_post_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &settings_post_uri);

    httpd_uri_t settings_reset_uri = {
        .uri = "/api/settings/reset",
        .method = HTTP_POST,
        .handler = settings_reset_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &settings_reset_uri);

    httpd_uri_t ota_get_uri = {
        .uri = "/ota",
        .method = HTTP_GET,
        .handler = ota_update_get_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &ota_get_uri);

    httpd_uri_t ota_post_uri = {
        .uri = "/ota/update",
        .method = HTTP_POST,
        .handler = ota_update_post_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &ota_post_uri);

    httpd_uri_t spiffs_post_uri = {
        .uri = "/ota/spiffs",
        .method = HTTP_POST,
        .handler = ota_spiffs_post_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &spiffs_post_uri);

    httpd_uri_t dli_uri = {
        .uri = "/api/dli_data",
        .method = HTTP_GET,
        .handler = dli_data_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &dli_uri);
    
    httpd_uri_t list_uri = {
        .uri = "/list",
        .method = HTTP_GET,
        .handler = list_files_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &list_uri);
    
    // Регистрация обработчиков статических файлов
    httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = static_file_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &root_uri);
    
    httpd_uri_t index_html_uri = {
        .uri = "/index.html",
        .method = HTTP_GET,
        .handler = static_file_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &index_html_uri);
    
    httpd_uri_t control_html_uri = {
        .uri = "/control.html",
        .method = HTTP_GET,
        .handler = static_file_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(server, &control_html_uri);
    
    ESP_LOGI(TAG, "All handlers registered successfully");
    ESP_LOGI(TAG, "Server is ready on http://%s.local", MDNS_HOSTNAME);
    
    return server;
}

// Запуск mDNS сервиса
static void start_mdns_service(void)
{
    ESP_LOGI(TAG, "Starting mDNS service...");
    
    esp_err_t err = mdns_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mDNS init failed: %s", esp_err_to_name(err));
        return;
    }
    
    err = mdns_hostname_set(MDNS_HOSTNAME);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mDNS hostname set failed: %s", esp_err_to_name(err));
        return;
    }
    
    mdns_instance_name_set("Feeder Control System");
    
    err = mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mDNS service add failed: %s", esp_err_to_name(err));
        return;
    }
    
    ESP_LOGI(TAG, "mDNS started successfully!");
    ESP_LOGI(TAG, "Open in browser: http://%s.local", MDNS_HOSTNAME);
}

// Обработчик событий WiFi
static void wifi_event_handler(void* arg, esp_event_base_t event_base, 
                                int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGI(TAG, "Wi-Fi disconnected, reconnecting...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "");
        ESP_LOGI(TAG, "╔══════════════════════════════════════════╗");
        ESP_LOGI(TAG, "║         WiFi Connected!                  ║");
        ESP_LOGI(TAG, "╠══════════════════════════════════════════╣");
        ESP_LOGI(TAG, "║  IP Address: " IPSTR "                 ║", IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "║  Hostname:   %-27s ║", MDNS_HOSTNAME);
        ESP_LOGI(TAG, "╠══════════════════════════════════════════╣");
        ESP_LOGI(TAG, "║  Try: http://%s.local", MDNS_HOSTNAME);
        ESP_LOGI(TAG, "║  Or:   http://" IPSTR, IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "╚══════════════════════════════════════════╝");
        ESP_LOGI(TAG, "");
        
        start_mdns_service();
        start_webserver();
    }
}

// Задача WiFi и HTTP сервера
void http_server_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Initializing WiFi...");
    
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();
    assert(sta_netif);
    
    esp_netif_set_hostname(sta_netif, MDNS_HOSTNAME);
    ESP_LOGI(TAG, "Hostname set to: %s", MDNS_HOSTNAME);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, 
                                                         &wifi_event_handler, NULL, &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, 
                                                         &wifi_event_handler, NULL, &instance_got_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    
    ESP_LOGI(TAG, "WiFi started");
    
    vTaskDelete(NULL);
}