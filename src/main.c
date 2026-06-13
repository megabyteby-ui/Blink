#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_sntp.h"
#include "config.h"
#include "sensor_manager.h"
#include "web_server.h"
#include "memory_monitor.h"
#include "light_control.h"  
#include "settings.h"

// Удаляем эту строку - TAG уже определен в config.h
// static const char *TAG = "FEEDER";

// Функция синхронизации времени
static void initialize_sntp(void)
{
    ESP_LOGI(TAG, "Initializing SNTP");
    
    // Используем новые API
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();
}

void app_main(void)
{
    ESP_LOGI(TAG, "Starting System...");

    // Инициализация NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    
    // Инициализация мьютекса для защиты данных датчиков
    init_sensor_mutex();

    // Вывод информации о памяти при старте
    print_memory_info();

    // Создание задач FreeRTOS
    xTaskCreate(sensor_task, "dht22_read", 4096, NULL, 2, NULL);
    xTaskCreate(http_server_task, "http_server", 16384, NULL, 5, NULL);
    xTaskCreate(cloud_task, "cloud_task", 8192, NULL, 1, NULL);
    xTaskCreate(light_sensor_task, "light_sensor", 4096, NULL, 3, NULL);
    xTaskCreate(light_control_task, "light_control", 4096, NULL, 4, NULL);
    
    // Ждем подключения WiFi (5 секунд достаточно для получения IP)
    vTaskDelay(5000 / portTICK_PERIOD_MS);
    
    // Инициализация NTP для синхронизации времени
    initialize_sntp();
    
    // Ждем синхронизации времени (максимум 15 секунд)
    int retry = 0;
    const int retry_count = 15;
    while (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET && retry < retry_count) {
        ESP_LOGI(TAG, "Waiting for time synchronization... (%d/%d)", retry + 1, retry_count);
        vTaskDelay(1000 / portTICK_PERIOD_MS);
        retry++;
    }
    
    // Установка часового пояса (Москва UTC+3)
    setenv("TZ", "MSK-3", 1);
    tzset();
    
    time_t now = time(NULL);
    struct tm timeinfo;
    localtime_r(&now, &timeinfo);
    
    char strftime_buf[64];
    strftime(strftime_buf, sizeof(strftime_buf), "%c", &timeinfo);
    ESP_LOGI(TAG, "Current time: %s", strftime_buf);
    
    ESP_LOGI(TAG, "System initialized successfully");
}