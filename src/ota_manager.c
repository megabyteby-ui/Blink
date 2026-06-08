#include "ota_manager.h"
#include "config.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_http_server.h"
#include "esp_spiffs.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *OTA_TAG = "OTA";

// HTML страница для загрузки прошивки
static const char *OTA_HTML = 
"<!DOCTYPE html>"
"<html>"
"<head>"
"    <meta charset='UTF-8'>"
"    <title>OTA Update</title>"
"    <style>"
"        body { font-family: Arial; background: #1e1f1c; color: #f8f8f2; text-align: center; padding: 50px; }"
"        h1 { color: #a6e22e; }"
"        .container { max-width: 500px; margin: 0 auto; background: #272822; padding: 30px; border-radius: 15px; }"
"        input[type='file'] { margin: 20px 0; padding: 10px; background: #3e3d32; border: none; color: #f8f8f2; border-radius: 5px; width: 100%; }"
"        input[type='submit'] { background: #a6e22e; color: #1e1f1c; border: none; padding: 15px 30px; font-size: 16px; border-radius: 25px; cursor: pointer; }"
"        .progress { width: 100%; height: 20px; background: #3e3d32; border-radius: 10px; margin: 20px 0; overflow: hidden; }"
"        .progress-bar { width: 0%; height: 100%; background: #a6e22e; transition: width 0.3s; }"
"        #status { margin-top: 20px; }"
"    </style>"
"</head>"
"<body>"
"    <div class='container'>"
"        <h1>📦 OTA Update</h1>"
"        <p>Select firmware file (.bin) to upload</p>"
"        <form id='uploadForm' enctype='multipart/form-data' method='POST' action='/ota/update'>"
"            <input type='file' name='firmware' accept='.bin' required>"
"            <br>"
"            <input type='submit' value='Upload & Update'>"
"        </form>"
"        <div class='progress'><div class='progress-bar' id='progressBar'></div></div>"
"        <div id='status'></div>"
"        <p style='margin-top:20px;'><a href='/' style='color:#66d9ef;'>← Back to Dashboard</a></p>"
"    </div>"
"    <script>"
"        const form = document.getElementById('uploadForm');"
"        const progressBar = document.getElementById('progressBar');"
"        const status = document.getElementById('status');"
"        "
"        form.onsubmit = async (e) => {"
"            e.preventDefault();"
"            const formData = new FormData(form);"
"            const xhr = new XMLHttpRequest();"
"            "
"            xhr.upload.onprogress = (event) => {"
"                if (event.lengthComputable) {"
"                    const percent = (event.loaded / event.total) * 100;"
"                    progressBar.style.width = percent + '%';"
"                    status.innerHTML = 'Uploading: ' + Math.round(percent) + '%';"
"                }"
"            };"
"            "
"            xhr.onload = () => {"
"                if (xhr.status === 200) {"
"                    status.innerHTML = '✅ Update started! ESP will reboot...';"
"                    progressBar.style.width = '100%';"
"                    setTimeout(() => { location.reload(); }, 5000);"
"                } else {"
"                    status.innerHTML = '❌ Error: ' + xhr.statusText;"
"                }"
"            };"
"            "
"            xhr.onerror = () => {"
"                status.innerHTML = '❌ Network error';"
"            };"
"            "
"            xhr.open('POST', '/ota/update', true);"
"            xhr.send(formData);"
"        };"
"    </script>"
"</body>"
"</html>";

// GET обработчик - показывает страницу загрузки
esp_err_t ota_update_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, OTA_HTML, strlen(OTA_HTML));
    return ESP_OK;
}

// POST обработчик - принимает файл прошивки
esp_err_t ota_update_post_handler(httpd_req_t *req)
{
    char buf[1024];
    int received = 0;
    int total_size = req->content_len;
    
    ESP_LOGI(OTA_TAG, "Starting OTA update, size: %d bytes", total_size);
    
    // Получаем информацию о текущем разделе
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL) {
        ESP_LOGE(OTA_TAG, "No OTA partition found");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "Writing to partition: %s, type: %d, subtype: %d",
             update_partition->label, update_partition->type, update_partition->subtype);
    
    // Начинаем OTA обновление
    esp_ota_handle_t ota_handle;
    esp_err_t ret = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &ota_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_begin failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Принимаем и записываем данные
    while (received < total_size) {
        int remaining = total_size - received;
        int to_read = (remaining < sizeof(buf)) ? remaining : sizeof(buf);
        
        int read_len = httpd_req_recv(req, buf, to_read);
        if (read_len <= 0) {
            if (read_len == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            ESP_LOGE(OTA_TAG, "Socket error");
            esp_ota_abort(ota_handle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        ret = esp_ota_write(ota_handle, buf, read_len);
        if (ret != ESP_OK) {
            ESP_LOGE(OTA_TAG, "esp_ota_write failed: %s", esp_err_to_name(ret));
            esp_ota_abort(ota_handle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        received += read_len;
        
        // Логируем прогресс каждые 100KB
        if (received % 102400 == 0 || received == total_size) {
            ESP_LOGI(OTA_TAG, "Progress: %d/%d bytes (%d%%)", 
                     received, total_size, (received * 100) / total_size);
        }
    }
    
    // Завершаем OTA обновление
    ret = esp_ota_end(ota_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_end failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Устанавливаем загрузочный раздел
    ret = esp_ota_set_boot_partition(update_partition);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "OTA update successful! Rebooting...");
    
    httpd_resp_sendstr(req, "OK");
    
    // Перезагрузка через 2 секунды
    vTaskDelay(2000 / portTICK_PERIOD_MS);
    esp_restart();
    
    return ESP_OK;
}

// HTML страница для загрузки файлов SPIFFS
static const char *SPIFFS_HTML = 
"<!DOCTYPE html>"
"<html>"
"<head>"
"    <meta charset='UTF-8'>"
"    <title>SPIFFS Update</title>"
"    <style>"
"        body { font-family: Arial; background: #1e1f1c; color: #f8f8f2; text-align: center; padding: 50px; }"
"        h1 { color: #a6e22e; }"
"        .container { max-width: 500px; margin: 0 auto; background: #272822; padding: 30px; border-radius: 15px; }"
"        input[type='file'] { margin: 20px 0; padding: 10px; background: #3e3d32; border: none; color: #f8f8f2; border-radius: 5px; width: 100%; }"
"        input[type='submit'] { background: #66d9ef; color: #1e1f1c; border: none; padding: 15px 30px; font-size: 16px; border-radius: 25px; cursor: pointer; }"
"        .progress { width: 100%; height: 20px; background: #3e3d32; border-radius: 10px; margin: 20px 0; overflow: hidden; }"
"        .progress-bar { width: 0%; height: 100%; background: #66d9ef; transition: width 0.3s; }"
"        #status { margin-top: 20px; }"
"        .nav { margin-top: 20px; }"
"        .nav a { color: #66d9ef; margin: 0 10px; }"
"    </style>"
"</head>"
"<body>"
"    <div class='container'>"
"        <h1>📄 SPIFFS Update</h1>"
"        <p>Upload spiffs.bin to update web files</p>"
"        <form id='uploadForm' enctype='multipart/form-data' method='POST' action='/ota/spiffs'>"
"            <input type='file' name='firmware' accept='.bin' required>"
"            <br>"
"            <input type='submit' value='Upload SPIFFS'>"
"        </form>"
"        <div class='progress'><div class='progress-bar' id='progressBar'></div></div>"
"        <div id='status'></div>"
"        <div class='nav'>"
"            <a href='/'>← Dashboard</a> | "
"            <a href='/ota'>📦 Firmware OTA</a>"
"        </div>"
"    </div>"
"    <script>"
"        const form = document.getElementById('uploadForm');"
"        const progressBar = document.getElementById('progressBar');"
"        const status = document.getElementById('status');"
"        "
"        form.onsubmit = async (e) => {"
"            e.preventDefault();"
"            const formData = new FormData(form);"
"            const xhr = new XMLHttpRequest();"
"            "
"            xhr.upload.onprogress = (event) => {"
"                if (event.lengthComputable) {"
"                    const percent = (event.loaded / event.total) * 100;"
"                    progressBar.style.width = percent + '%';"
"                    status.innerHTML = 'Uploading: ' + Math.round(percent) + '%';"
"                }"
"            };"
"            "
"            xhr.onload = () => {"
"                if (xhr.status === 200) {"
"                    status.innerHTML = '✅ SPIFFS updated! Rebooting...';"
"                    progressBar.style.width = '100%';"
"                    setTimeout(() => { location.reload(); }, 3000);"
"                } else {"
"                    status.innerHTML = '❌ Error: ' + xhr.statusText;"
"                }"
"            };"
"            "
"            xhr.onerror = () => { status.innerHTML = '❌ Network error'; };"
"            xhr.open('POST', '/ota/spiffs', true);"
"            xhr.send(formData);"
"        };"
"    </script>"
"</body>"
"</html>";

// GET обработчик для страницы SPIFFS
esp_err_t ota_spiffs_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, SPIFFS_HTML, strlen(SPIFFS_HTML));
    return ESP_OK;
}

// POST обработчик для загрузки SPIFFS
esp_err_t ota_spiffs_post_handler(httpd_req_t *req)
{
    char *buf = malloc(8192);
    if (buf == NULL) {
        ESP_LOGE(OTA_TAG, "Failed to allocate buffer");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    int received = 0;
    int total_size = req->content_len;
    
    ESP_LOGI(OTA_TAG, "Starting SPIFFS update, size: %d bytes", total_size);
    
    // Находим раздел SPIFFS
    const esp_partition_t *spiffs_partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
    
    if (spiffs_partition == NULL) {
        ESP_LOGE(OTA_TAG, "SPIFFS partition not found!");
        free(buf);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Отмонтируем SPIFFS перед записью
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = spiffs_partition->label,
        .max_files = 5,
        .format_if_mount_failed = false
    };
    esp_vfs_spiffs_unregister(spiffs_partition->label);
    ESP_LOGI(OTA_TAG, "SPIFFS unmounted for update");
    
    // Стираем раздел
    esp_err_t ret = esp_partition_erase_range(spiffs_partition, 0, spiffs_partition->size);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "Failed to erase SPIFFS partition: %s", esp_err_to_name(ret));
        free(buf);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    ESP_LOGI(OTA_TAG, "SPIFFS partition erased");
    
    // Записываем новые данные
    int offset = 0;
    while (received < total_size) {
        int remaining = total_size - received;
        int to_read = (remaining < 8192) ? remaining : 8192;
        
        int read_len = httpd_req_recv(req, buf, to_read);
        if (read_len <= 0) {
            if (read_len == HTTPD_SOCK_ERR_TIMEOUT) continue;
            ESP_LOGE(OTA_TAG, "Socket error");
            free(buf);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        ret = esp_partition_write(spiffs_partition, offset, buf, read_len);
        if (ret != ESP_OK) {
            ESP_LOGE(OTA_TAG, "Write failed at offset %d: %s", offset, esp_err_to_name(ret));
            free(buf);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        received += read_len;
        offset += read_len;
        
        if (received % 65536 == 0 || received == total_size) {
            ESP_LOGI(OTA_TAG, "SPIFFS progress: %d/%d bytes (%d%%)", 
                     received, total_size, (received * 100) / total_size);
        }
    }
    
    free(buf);
    
    ESP_LOGI(OTA_TAG, "SPIFFS update successful! Rebooting...");
    httpd_resp_sendstr(req, "OK");
    
    vTaskDelay(1000 / portTICK_PERIOD_MS);
    esp_restart();
    
    return ESP_OK;
}