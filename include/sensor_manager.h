#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"

// Структура для хранения всех данных с датчиков
typedef struct {
    float temperature;
    float humidity;
    int cloud_cover;
    float light_level;
    int data_valid;
    int cloud_valid;
    int light_valid;
    portMUX_TYPE mutex;  // Убираем volatile
} sensor_data_t;

// Глобальная переменная
extern sensor_data_t sensor_data;  // Убираем volatile

// Функции модуля
void init_sensor_mutex(void);
void sensor_task(void *pvParameter);
void cloud_task(void *pvParameters);
void light_sensor_task(void *pvParameters);

#endif