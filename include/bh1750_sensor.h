#ifndef BH1750_SENSOR_H
#define BH1750_SENSOR_H

#include "esp_err.h"          // Для esp_err_t
#include "driver/i2c_types.h" // Для i2c_port_t
#include "hal/gpio_types.h"   // Для gpio_num_t
#include "freertos/FreeRTOS.h" // Для pdMS_TO_TICKS

// Режимы работы BH1750
typedef enum {
    BH1750_MODE_CONT_HIGH_RES = 0x10,   // Непрерывный режим, высокое разрешение (1 люкс), 120ms
    BH1750_MODE_CONT_HIGH_RES2 = 0x11,  // Непрерывный режим, высокое разрешение (0.5 люкс), 120ms
    BH1750_MODE_CONT_LOW_RES = 0x13,    // Непрерывный режим, низкое разрешение (4 люкс), 16ms
    BH1750_MODE_ONE_HIGH_RES = 0x20,    // Одиночное измерение, высокое разрешение (1 люкс), 120ms
    BH1750_MODE_ONE_HIGH_RES2 = 0x21,   // Одиночное измерение, высокое разрешение (0.5 люкс), 120ms
    BH1750_MODE_ONE_LOW_RES = 0x23      // Одиночное измерение, низкое разрешение (4 люкс), 16ms
} bh1750_mode_t;

// Функции для работы с BH1750
esp_err_t bh1750_init(i2c_port_t i2c_port, gpio_num_t scl_pin, gpio_num_t sda_pin);
esp_err_t bh1750_set_mode(bh1750_mode_t mode);
esp_err_t bh1750_read_light(float *lux);

#endif // BH1750_SENSOR_H