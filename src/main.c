#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_system.h"
#include "config.h"
#include "sensor_manager.h"
#include "web_server.h"
#include "memory_monitor.h"
#include "light_control.h"  
#include "settings.h"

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
    init_settings();
    system_settings_t *settings = get_settings();
ESP_LOGI(TAG, "Current light settings:");
ESP_LOGI(TAG, "  Schedule: %02d:%02d - %02d:%02d", 
         settings->light.start_hour, settings->light.start_minute,
         settings->light.end_hour, settings->light.end_minute);
ESP_LOGI(TAG, "  DLI target: %.1f", settings->light.dli_target);
ESP_LOGI(TAG, "  Light threshold: %d", settings->light.light_threshold);
ESP_LOGI(TAG, "  Auto mode: %s", settings->light.auto_mode ? "ON" : "OFF");
    // Инициализация мьютекса для защиты данных датчиков
    init_sensor_mutex();

    // Вывод информации о памяти при старте
    print_memory_info();


    // Создание задач FreeRTOS
    xTaskCreate(sensor_task, "dht22_read", 4096, NULL, 2, NULL);
    xTaskCreate(http_server_task, "http_server", 16384, NULL, 5, NULL);
    xTaskCreate(cloud_task, "cloud_task", 8192, NULL, 1, NULL);
    xTaskCreate(light_sensor_task, "light_sensor", 4096, NULL, 3, NULL);
    xTaskCreate(light_control_task, "light_control", 4096, NULL, 4, NULL);  // Новая задача
    
    ESP_LOGI(TAG, "System initialized successfully");
}