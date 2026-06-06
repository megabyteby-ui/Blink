#include "bh1750_sensor.h"
#include "config.h"
#include "esp_log.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *BH_TAG = "BH1750";
static i2c_master_bus_handle_t bus_handle = NULL;
static i2c_master_dev_handle_t dev_handle = NULL;
static bool initialized = false;

// Инициализация I2C и датчика
esp_err_t bh1750_init(i2c_port_t i2c_port, gpio_num_t scl_pin, gpio_num_t sda_pin)
{
    ESP_LOGI(BH_TAG, "Initializing I2C for BH1750");
    
    i2c_master_bus_config_t i2c_mst_config = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = i2c_port,
        .scl_io_num = scl_pin,
        .sda_io_num = sda_pin,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    
    esp_err_t ret = i2c_new_master_bus(&i2c_mst_config, &bus_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(BH_TAG, "Failed to create I2C master bus: %s", esp_err_to_name(ret));
        return ret;
    }
    
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BH1750_ADDR,
        .scl_speed_hz = I2C_FREQ_HZ,
    };
    
    ret = i2c_master_bus_add_device(bus_handle, &dev_cfg, &dev_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(BH_TAG, "Failed to add BH1750 device: %s", esp_err_to_name(ret));
        return ret;
    }
    
    ret = i2c_master_probe(bus_handle, BH1750_ADDR, 1000);
    if (ret != ESP_OK) {
        ESP_LOGW(BH_TAG, "BH1750 not found on address 0x%02X! Check wiring.", BH1750_ADDR);
        return ret;
    }
    
    ESP_LOGI(BH_TAG, "BH1750 found on address 0x%02X", BH1750_ADDR);
    initialized = true;
    ESP_LOGI(BH_TAG, "BH1750 initialized successfully");
    return ESP_OK;
}

// Установка режима работы
esp_err_t bh1750_set_mode(bh1750_mode_t mode)
{
    if (!initialized || dev_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    
    uint8_t cmd = (uint8_t)mode;
    esp_err_t ret = i2c_master_transmit(dev_handle, &cmd, 1, 1000);
    
    if (ret != ESP_OK) {
        ESP_LOGE(BH_TAG, "Failed to set mode 0x%02X: %s", mode, esp_err_to_name(ret));
    }
    
    return ret;
}

// Чтение уровня освещенности
esp_err_t bh1750_read_light(float *lux)
{
    if (lux == NULL || !initialized || dev_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    
    *lux = 0.0f;
    
    uint8_t cmd = 0x20;  // BH1750_MODE_ONE_HIGH_RES
    esp_err_t ret = i2c_master_transmit(dev_handle, &cmd, 1, 1000);
    if (ret != ESP_OK) {
        ESP_LOGE(BH_TAG, "Failed to send measurement command: %s", esp_err_to_name(ret));
        return ret;
    }
    
    vTaskDelay(pdMS_TO_TICKS(200));
    
    uint8_t data[2] = {0};
    ret = i2c_master_receive(dev_handle, data, 2, 1000);
    if (ret != ESP_OK) {
        ESP_LOGE(BH_TAG, "Failed to read measurement: %s", esp_err_to_name(ret));
        return ret;
    }
    
    uint16_t raw = ((uint16_t)data[0] << 8) | data[1];
    *lux = raw / 1.2f;
    
    return ESP_OK;
}