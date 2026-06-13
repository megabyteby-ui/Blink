#ifndef LIGHT_CONTROL_H
#define LIGHT_CONTROL_H

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Функции для управления освещением
void init_light_control(void);
void light_control_task(void *pvParameters);
void update_light_measurement(float lux);
bool is_light_active(void);
float get_current_dli(void);
float get_dli_target(void);
void reset_dli_data(void);  // Добавить функцию сброса

#ifdef __cplusplus
}
#endif

#endif