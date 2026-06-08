#ifndef OTA_MANAGER_H
#define OTA_MANAGER_H

#include "esp_http_server.h"

// Функции для OTA прошивки
esp_err_t ota_update_get_handler(httpd_req_t *req);
esp_err_t ota_update_post_handler(httpd_req_t *req);

// Функции для OTA файловой системы (SPIFFS)
esp_err_t ota_spiffs_get_handler(httpd_req_t *req);
esp_err_t ota_spiffs_post_handler(httpd_req_t *req);

#endif