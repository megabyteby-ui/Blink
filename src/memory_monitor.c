#include "memory_monitor.h"
#include "config.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_flash.h"
#include "esp_chip_info.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void print_memory_info(void)
{
    // Информация о heap (ОЗУ)
    size_t free_heap = esp_get_free_heap_size();
    size_t min_free_heap = esp_get_minimum_free_heap_size();
    size_t total_heap = heap_caps_get_total_size(MALLOC_CAP_8BIT);
    size_t free_heap_caps = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    size_t largest_free_block = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    
    // Информация о flash (ПЗУ)
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    uint32_t flash_size;
    if (esp_flash_get_size(NULL, &flash_size) != ESP_OK) {
        flash_size = 0;
    }
    
    ESP_LOGI(TAG, "=== Memory Information ===");
    ESP_LOGI(TAG, "RAM (heap):");
    ESP_LOGI(TAG, "  Total: %u bytes", (unsigned int)total_heap);
    ESP_LOGI(TAG, "  Free: %u bytes", (unsigned int)free_heap);
    ESP_LOGI(TAG, "  Minimum free: %u bytes", (unsigned int)min_free_heap);
    ESP_LOGI(TAG, "  Free (8-bit): %u bytes", (unsigned int)free_heap_caps);
    ESP_LOGI(TAG, "  Largest free block: %u bytes", (unsigned int)largest_free_block);
    ESP_LOGI(TAG, "Flash:");
    ESP_LOGI(TAG, "  Chip size: %lu bytes (%lu MB)", flash_size, flash_size / (1024 * 1024));
    ESP_LOGI(TAG, "  Chip model: %s", (chip_info.model == CHIP_ESP32) ? "ESP32" : "Unknown");
    ESP_LOGI(TAG, "  Cores: %d", chip_info.cores);
    ESP_LOGI(TAG, "  Revision: %d", chip_info.revision);
    ESP_LOGI(TAG, "===========================");
}

void memory_monitor_task(void *pvParameter)
{
    print_memory_info();
    
    while (1) {
        vTaskDelay(30000 / portTICK_PERIOD_MS); // каждые 30 секунд
        print_memory_info();
    }
}