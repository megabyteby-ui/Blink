#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdint.h>
#include <stdbool.h>

// Структура для хранения настроек системы
typedef struct {
    struct {
        int start_hour;
        int start_minute;
        int end_hour;
        int end_minute;
        float dli_target;
        int light_threshold;
        bool auto_mode;
    } light;
    
    struct {
        int feed_interval_hours;
        int feed_duration_sec;
        bool schedule_enabled;
    } feeder;
    
    struct {
        char timezone[32];
        bool ntp_enabled;
        char ntp_server[64];
    } system;
} system_settings_t;

// Функции для работы с настройками
void init_settings(void);
void save_settings(void);
void load_settings(void);
void reset_to_defaults(void);
system_settings_t* get_settings(void);
void mark_settings_dirty(void);
void flush_settings(void);  

#endif