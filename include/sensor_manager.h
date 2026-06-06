#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "driver/gpio.h"

// Структура для хранения всех данных с датчиков
typedef struct {
    float temperature;
    float humidity;
    int cloud_cover;
    float light_level;      // НОВОЕ: освещенность в люксах
    int data_valid;         // 1 - данные DHT валидны, 0 - нет
    int cloud_valid;        // 1 - данные облачности валидны, 0 - нет
    int light_valid;        // НОВОЕ: 1 - данные освещенности валидны, 0 - нет
    portMUX_TYPE mutex;     // Мьютекс для потокобезопасного доступа
} sensor_data_t;

// Глобальная переменная, доступная из других модулей
extern volatile sensor_data_t sensor_data;

// Функции модуля
void init_sensor_mutex(void);
void sensor_task(void *pvParameter);
void cloud_task(void *pvParameters);
void light_sensor_task(void *pvParameters);  // НОВАЯ задача

#endif // SENSOR_MANAGER_H