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

void app_main(void)
{
    ESP_LOGI(TAG, "Starting Feeder System...");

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
xTaskCreate(sensor_task, "dht22_read", 2048, NULL, 2, NULL);
xTaskCreate(http_server_task, "http_server", 8192, NULL, 5, NULL);
xTaskCreate(cloud_task, "cloud_task", 4096, NULL, 1, NULL);
xTaskCreate(light_sensor_task, "light_sensor", 4096, NULL, 3, NULL);
    
    ESP_LOGI(TAG, "System initialized successfully");
}