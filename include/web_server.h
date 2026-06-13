#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "esp_http_server.h"
extern bool rele1_state;
extern bool rele2_state;

httpd_handle_t start_webserver(void);
void http_server_task(void *pvParameters);

esp_err_t index_handler(httpd_req_t *req);
esp_err_t feed_handler(httpd_req_t *req);
esp_err_t sensor_data_handler(httpd_req_t *req);
esp_err_t rele_state_handler(httpd_req_t *req);

#endif