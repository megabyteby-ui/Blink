#ifndef CONFIG_H
#define CONFIG_H

// Тег для логов
#define TAG "FEEDER"

// Настройки WiFi
#define WIFI_SSID "Mega"
#define WIFI_PASSWORD "87651234"

// mDNS имя устройства
#define MDNS_HOSTNAME "feeder"       // Будет доступен как feeder.local


// Пины
#define DHT_GPIO 17
#define LED_PIN GPIO_NUM_2
#define RELE1_PIN GPIO_NUM_18
#define RELE2_PIN GPIO_NUM_19

// I2C пины для BH1750
#define I2C_SCL_PIN GPIO_NUM_22
#define I2C_SDA_PIN GPIO_NUM_21
#define I2C_FREQ_HZ 100000  // 100 кГц стандартная частота

// Адрес BH1750 на шине I2C
#define BH1750_ADDR 0x23    // Обычно 0x23 (ADDR пин в GND) или 0x5C (ADDR пин в VCC)

// Размер буфера для HTTP-ответов
#define HTTP_RESPONSE_BUFFER_SIZE 1024

// Координаты для прогноза погоды
#define LATITUDE 55.1688
#define LONGITUDE 30.218



#endif // CONFIG_H