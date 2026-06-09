#include "web_server.h"
#include "sensor_manager.h"
#include "config.h"
#include "ota_manager.h"         // ← Добавить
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


// Состояние реле
static bool rele1_state = true;  // true - выключено, false - включено
static bool rele2_state = true;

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

// Обработчик главной страницы
esp_err_t index_handler(httpd_req_t *req)
{
    const char* filepath = "/spiffs/index.html";
    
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
    
    ESP_LOGW(TAG, "SPIFFS file not found, using fallback page");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, FALLBACK_HTML, strlen(FALLBACK_HTML));
    return ESP_OK;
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

// Обработка состояния реле 1 и 2
esp_err_t rele_state_handler(httpd_req_t *req)
{
    char json_response[128];
    
    snprintf(json_response, sizeof(json_response),
             "{\"rele1\": %s, \"rele2\": %s}",
             rele1_state ? "false" : "true",   // Инвертируем, так как true=выключено
             rele2_state ? "false" : "true");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_response, strlen(json_response));
    return ESP_OK;
}


// Инициализация SPIFFS
static esp_err_t init_spiffs(void)
{
    ESP_LOGI(TAG, "Initializing SPIFFS");
    
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = NULL,
        .max_files = 5,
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
    }
    
    return ESP_OK;
}



// Запуск веб-сервера
// Запуск веб-сервера
httpd_handle_t start_webserver(void)
{
    ESP_LOGI(TAG, "Starting web server...");
    
    if (init_spiffs() != ESP_OK) {
        ESP_LOGW(TAG, "SPIFFS not available, using fallback HTML");
    }
    
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 14;
    config.lru_purge_enable = true;
    config.stack_size = 8192;  // Уменьшим для начала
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
    
    // Регистрация URI обработчиков
    httpd_uri_t index_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = index_handler,
        .user_ctx = NULL
    };
    ret = httpd_register_uri_handler(server, &index_uri);
    if (ret != ESP_OK) ESP_LOGE(TAG, "Failed to register /");

    httpd_uri_t feed_uri = {
        .uri = "/feed",
        .method = HTTP_GET,
        .handler = feed_handler,
        .user_ctx = NULL
    };
    ret = httpd_register_uri_handler(server, &feed_uri);
    if (ret != ESP_OK) ESP_LOGE(TAG, "Failed to register /feed");

    httpd_uri_t sensor_uri = {
        .uri = "/api/sensor_data",
        .method = HTTP_GET,
        .handler = sensor_data_handler,
        .user_ctx = NULL
    };
    ret = httpd_register_uri_handler(server, &sensor_uri);
    if (ret != ESP_OK) ESP_LOGE(TAG, "Failed to register /api/sensor_data");

    httpd_uri_t rele_state_uri = {
        .uri = "/api/rele_state",
        .method = HTTP_GET,
        .handler = rele_state_handler,
        .user_ctx = NULL
    };
    ret = httpd_register_uri_handler(server, &rele_state_uri);
    if (ret != ESP_OK) ESP_LOGE(TAG, "Failed to register /api/rele_state");

    // OTA обработчики
    httpd_uri_t ota_get_uri = {
        .uri = "/ota",
        .method = HTTP_GET,
        .handler = ota_update_get_handler,
        .user_ctx = NULL
    };
    ret = httpd_register_uri_handler(server, &ota_get_uri);
    if (ret != ESP_OK) ESP_LOGE(TAG, "Failed to register /ota GET");

    httpd_uri_t ota_post_uri = {
        .uri = "/ota/update",
        .method = HTTP_POST,
        .handler = ota_update_post_handler,
        .user_ctx = NULL
    };
    ret = httpd_register_uri_handler(server, &ota_post_uri);
    if (ret != ESP_OK) ESP_LOGE(TAG, "Failed to register /ota/update");

    httpd_uri_t spiffs_post_uri = {
        .uri = "/ota/spiffs",
        .method = HTTP_POST,
        .handler = ota_spiffs_post_handler,
        .user_ctx = NULL
    };
    ret = httpd_register_uri_handler(server, &spiffs_post_uri);
    if (ret != ESP_OK) ESP_LOGE(TAG, "Failed to register /ota/spiffs");
    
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
    
    // Устанавливаем hostname
    err = mdns_hostname_set(MDNS_HOSTNAME);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mDNS hostname set failed: %s", esp_err_to_name(err));
        return;
    }
    
    // Устанавливаем instance name
    mdns_instance_name_set("Feeder Control System");
    
    // Добавляем сервис HTTP
    err = mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mDNS service add failed: %s", esp_err_to_name(err));
        return;
    }
    
    // Добавляем TXT запись с информацией
    mdns_service_txt_item_set("_http", "_tcp", "path", "/");
    
    // Проверяем, что mDNS работает
    ESP_LOGI(TAG, "mDNS started successfully!");
    ESP_LOGI(TAG, "Device available at: http://%s.local", MDNS_HOSTNAME);
    ESP_LOGI(TAG, "You can also use IP address directly");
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
        
        // Запускаем mDNS
        start_mdns_service();
        
        // Запускаем веб-сервер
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
    
    // Устанавливаем hostname
    esp_err_t ret = esp_netif_set_hostname(sta_netif, MDNS_HOSTNAME);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Hostname set to: %s", MDNS_HOSTNAME);
    } else {
        ESP_LOGW(TAG, "Failed to set hostname: %s", esp_err_to_name(ret));
    }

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