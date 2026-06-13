#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdint.h>
#include <stdbool.h>

// Структура для хранения настроек системы
typedef struct {
    // Настройки освещения
    struct {
        int start_hour;
        int start_minute;
        int end_hour;
        int end_minute;
        float dli_target;
        int light_threshold;  // порог освещенности для досветки (люкс)
        bool auto_mode;       // автоматический режим
    } light;
    
    // Настройки кормушки
    struct {
        int feed_interval_hours;  // интервал кормления (часы)
        int feed_duration_sec;     // длительность работы реле 2 (секунды)
        bool schedule_enabled;
    } feeder;
    
    // Общие настройки
    struct {
        char timezone[32];      // часовой пояс
        bool ntp_enabled;       // использовать NTP
        char ntp_server[64];    // NTP сервер
    } system;
} system_settings_t;

// Функции для работы с настройками
void init_settings(void);
void save_settings(void);
void load_settings(void);
void reset_to_defaults(void);
system_settings_t* get_settings(void);

#endif