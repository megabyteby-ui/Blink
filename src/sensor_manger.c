#include "sensor_manager.h"
#include "bh1750_sensor.h"
#include "config.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "cJSON.h"
#include "dht_espidf.h"
#include <string.h>

static char response_buffer[HTTP_RESPONSE_BUFFER_SIZE];

volatile sensor_data_t sensor_data = {
    .temperature = 0.0f,
    .humidity = 0.0f,
    .cloud_cover = 0,
    .light_level = 0.0f,
    .data_valid = 0,
    .cloud_valid = 0,
    .light_valid = 0,
    .mutex = portMUX_INITIALIZER_UNLOCKED
};

void init_sensor_mutex(void)
{
    portMUX_INITIALIZE(&sensor_data.mutex);
}

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    static int total_len = 0;
    
    switch (evt->event_id) {
        case HTTP_EVENT_ON_DATA:
            if (total_len + evt->data_len < HTTP_RESPONSE_BUFFER_SIZE) {
                memcpy(response_buffer + total_len, evt->data, evt->data_len);
                total_len += evt->data_len;
                response_buffer[total_len] = '\0';
            } else {
                ESP_LOGW(TAG, "Response buffer overflow");
                total_len = 0;
            }
            break;
        case HTTP_EVENT_ON_FINISH:
            total_len = 0;
            break;
        default:
            break;
    }
    return ESP_OK;
}

static esp_err_t get_cloud_cover(float latitude, float longitude, int *cloud_cover)
{
    if (cloud_cover == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    
    char url[256];
    snprintf(url, sizeof(url),
             "http://api.open-meteo.com/v1/forecast?"
             "latitude=%.4f&longitude=%.4f"
             "&current=cloud_cover",
             latitude, longitude);
    
    ESP_LOGI(TAG, "Requesting URL: %s", url);
    
    esp_http_client_config_t config = {
        .url = url,
        .event_handler = http_event_handler,
        .timeout_ms = 10000,
        .buffer_size = 512,
        .disable_auto_redirect = false,
    };
    
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG, "Failed to initialize HTTP client");
        return ESP_FAIL;
    }
    
    memset(response_buffer, 0, sizeof(response_buffer));
    esp_err_t err = esp_http_client_perform(client);
    int status_code = esp_http_client_get_status_code(client);
    ESP_LOGI(TAG, "HTTP status: %d", status_code);
    esp_http_client_cleanup(client);
    
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(err));
        return err;
    }
    
    if (status_code != 200) {
        ESP_LOGE(TAG, "Unexpected status code: %d", status_code);
        return ESP_FAIL;
    }
    
    ESP_LOGI(TAG, "Response: %s", response_buffer);
    
    cJSON *root = cJSON_Parse(response_buffer);
    if (root == NULL) {
        ESP_LOGE(TAG, "Failed to parse JSON");
        return ESP_FAIL;
    }
    
    cJSON *current = cJSON_GetObjectItem(root, "current");
    if (current == NULL) {
        ESP_LOGE(TAG, "Missing 'current' object in response");
        cJSON_Delete(root);
        return ESP_FAIL;
    }
    
    cJSON *cloud = cJSON_GetObjectItem(current, "cloud_cover");
    if (cloud == NULL) {
        ESP_LOGE(TAG, "Missing 'cloud_cover' field");
        cJSON_Delete(root);
        return ESP_FAIL;
    }
    
    *cloud_cover = cloud->valueint;
    ESP_LOGI(TAG, "Cloud cover: %d%%", *cloud_cover);
    cJSON_Delete(root);
    return ESP_OK;
}

void sensor_task(void *pvParameter)
{
    struct dht_reading dht_data;
    
    while (1) {
        dht_result_t res = read_dht_sensor_data((gpio_num_t)DHT_GPIO, DHT2X, &dht_data);
        
        portENTER_CRITICAL(&sensor_data.mutex);
        if (res == DHT_OK) {
            sensor_data.temperature = dht_data.temperature;
            sensor_data.humidity = dht_data.humidity;
            sensor_data.data_valid = 1;
        } else {
            sensor_data.data_valid = 0;
        }
        portEXIT_CRITICAL(&sensor_data.mutex);
        
        if (res == DHT_OK) {
            printf("🌡️ Temperature: %.1f°C | 💧 Humidity: %.1f%%\n", 
                   dht_data.temperature, dht_data.humidity);
        } else {
            printf("❌ DHT22 read error! Code: %d\n", res);
        }
        
        vTaskDelay(5000 / portTICK_PERIOD_MS);
    }
}

void cloud_task(void *pvParameters)
{
    vTaskDelay(10000 / portTICK_PERIOD_MS);
    
    while (1) {
        int cloud_percent = 0;
        
        ESP_LOGI(TAG, "Requesting cloud cover data...");
        esp_err_t ret = get_cloud_cover(LATITUDE, LONGITUDE, &cloud_percent);
        
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "Cloud cover: %d%%", cloud_percent);
            portENTER_CRITICAL(&sensor_data.mutex);
            sensor_data.cloud_cover = cloud_percent;
            sensor_data.cloud_valid = 1;
            portEXIT_CRITICAL(&sensor_data.mutex);
        } else {
            ESP_LOGE(TAG, "Failed to get cloud cover: %s", esp_err_to_name(ret));
            portENTER_CRITICAL(&sensor_data.mutex);
            sensor_data.cloud_valid = 0;
            portEXIT_CRITICAL(&sensor_data.mutex);
        }
        
        ESP_LOGI(TAG, "Next cloud request in 10 minutes");
        vTaskDelay(600000 / portTICK_PERIOD_MS);
    }
}

void light_sensor_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Light sensor task started");
    
    // Ждем полной инициализации системы
    vTaskDelay(2000 / portTICK_PERIOD_MS);
    
    // Инициализация BH1750
    esp_err_t ret = bh1750_init(I2C_NUM_0, I2C_SCL_PIN, I2C_SDA_PIN);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "BH1750 initialization failed!");
        vTaskDelete(NULL);
        return;
    }
    
    ESP_LOGI(TAG, "BH1750 ready, starting measurements...");
    vTaskDelay(1000 / portTICK_PERIOD_MS);
    
    while (1) {
        float lux = 0.0f;
        
        ret = bh1750_read_light(&lux);
        
        if (ret == ESP_OK) {
            portENTER_CRITICAL(&sensor_data.mutex);
            sensor_data.light_level = lux;
            sensor_data.light_valid = 1;
            portEXIT_CRITICAL(&sensor_data.mutex);
            
            ESP_LOGI(TAG, "💡 Light: %.1f lux", lux);
        } else {
            portENTER_CRITICAL(&sensor_data.mutex);
            sensor_data.light_valid = 0;
            portEXIT_CRITICAL(&sensor_data.mutex);
            
            ESP_LOGW(TAG, "Failed to read BH1750: %s", esp_err_to_name(ret));
        }
        
        vTaskDelay(2000 / portTICK_PERIOD_MS);
    }
}