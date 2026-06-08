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

// Общая HTML страница для OTA и SPIFFS
static const char *OTA_HTML = 
"<!DOCTYPE html>"
"<html>"
"<head>"
"    <meta charset='UTF-8'>"
"    <meta name='viewport' content='width=device-width, initial-scale=1.0'>"
"    <title>OTA Update</title>"
"    <style>"
"        * { margin: 0; padding: 0; box-sizing: border-box; }"
"        body {"
"            font-family: 'Segoe UI', Arial, sans-serif;"
"            background: linear-gradient(135deg, #1e1f1c 0%, #272822 100%);"
"            min-height: 100vh;"
"            padding: 20px;"
"            color: #f8f8f2;"
"        }"
"        .container {"
"            max-width: 600px;"
"            margin: 0 auto;"
"        }"
"        h1 {"
"            text-align: center;"
"            color: #a6e22e;"
"            margin-bottom: 30px;"
"            font-size: 28px;"
"        }"
"        .card {"
"            background: rgba(39, 40, 34, 0.95);"
"            border-radius: 15px;"
"            padding: 25px;"
"            margin-bottom: 20px;"
"            border: 1px solid rgba(166, 226, 46, 0.2);"
"        }"
"        .card h2 {"
"            color: #f92672;"
"            font-size: 18px;"
"            margin-bottom: 15px;"
"            padding-left: 10px;"
"            border-left: 3px solid #a6e22e;"
"        }"
"        .card p {"
"            color: #75715e;"
"            margin-bottom: 15px;"
"            font-size: 13px;"
"        }"
"        input[type='file'] {"
"            margin: 10px 0;"
"            padding: 12px;"
"            background: #3e3d32;"
"            border: 1px solid #555;"
"            color: #f8f8f2;"
"            border-radius: 8px;"
"            width: 100%;"
"            cursor: pointer;"
"        }"
"        input[type='file']:hover {"
"            border-color: #a6e22e;"
"        }"
"        .btn {"
"            padding: 12px 30px;"
"            font-size: 15px;"
"            font-weight: bold;"
"            border: none;"
"            border-radius: 25px;"
"            cursor: pointer;"
"            width: 100%;"
"            margin-top: 10px;"
"            transition: all 0.3s ease;"
"        }"
"        .btn-firmware {"
"            background: linear-gradient(135deg, #a6e22e 0%, #7cb518 100%);"
"            color: #1e1f1c;"
"        }"
"        .btn-firmware:hover {"
"            transform: translateY(-2px);"
"            box-shadow: 0 5px 20px rgba(166, 226, 46, 0.4);"
"        }"
"        .btn-spiffs {"
"            background: linear-gradient(135deg, #66d9ef 0%, #3498db 100%);"
"            color: #1e1f1c;"
"        }"
"        .btn-spiffs:hover {"
"            transform: translateY(-2px);"
"            box-shadow: 0 5px 20px rgba(102, 217, 239, 0.4);"
"        }"
"        .progress {"
"            width: 100%;"
"            height: 20px;"
"            background: #3e3d32;"
"            border-radius: 10px;"
"            margin: 15px 0;"
"            overflow: hidden;"
"            display: none;"
"        }"
"        .progress-bar {"
"            width: 0%;"
"            height: 100%;"
"            border-radius: 10px;"
"            transition: width 0.3s;"
"        }"
"        .progress-bar.firmware { background: linear-gradient(90deg, #a6e22e, #7cb518); }"
"        .progress-bar.spiffs { background: linear-gradient(90deg, #66d9ef, #3498db); }"
"        .status {"
"            margin-top: 10px;"
"            padding: 10px;"
"            border-radius: 8px;"
"            font-size: 13px;"
"            display: none;"
"        }"
"        .status.success {"
"            background: rgba(166, 226, 46, 0.2);"
"            border: 1px solid #a6e22e;"
"            color: #a6e22e;"
"        }"
"        .status.error {"
"            background: rgba(249, 38, 114, 0.2);"
"            border: 1px solid #f92672;"
"            color: #f92672;"
"        }"
"        .nav {"
"            text-align: center;"
"            margin-top: 20px;"
"        }"
"        .nav a {"
"            color: #66d9ef;"
"            text-decoration: none;"
"            font-size: 14px;"
"        }"
"        .nav a:hover { text-decoration: underline; }"
"        .divider {"
"            text-align: center;"
"            color: #75715e;"
"            margin: 10px 0;"
"            font-size: 12px;"
"        }"
"    </style>"
"</head>"
"<body>"
"    <div class='container'>"
"        <h1>📦 OTA Update Center</h1>"
"        "
"        <!-- Карточка обновления прошивки -->"
"        <div class='card'>"
"            <h2>🔧 Firmware Update</h2>"
"            <p>Upload firmware.bin to update the entire system (includes code + web interface)</p>"
"            <form id='firmwareForm'>"
"                <input type='file' id='firmwareFile' accept='.bin' required>"
"                <button type='submit' class='btn btn-firmware'>⬆ Upload Firmware</button>"
"            </form>"
"            <div class='progress' id='firmwareProgress'>"
"                <div class='progress-bar firmware' id='firmwareBar'></div>"
"            </div>"
"            <div class='status' id='firmwareStatus'></div>"
"        </div>"
"        "
"        <div class='divider'>— or —</div>"
"        "
"        <!-- Карточка обновления SPIFFS -->"
"        <div class='card'>"
"            <h2>📄 Web Files Update (SPIFFS)</h2>"
"            <p>Upload spiffs.bin to update only HTML/CSS/JS files (faster, no full reboot needed)</p>"
"            <form id='spiffsForm'>"
"                <input type='file' id='spiffsFile' accept='.bin' required>"
"                <button type='submit' class='btn btn-spiffs'>⬆ Upload SPIFFS</button>"
"            </form>"
"            <div class='progress' id='spiffsProgress'>"
"                <div class='progress-bar spiffs' id='spiffsBar'></div>"
"            </div>"
"            <div class='status' id='spiffsStatus'></div>"
"        </div>"
"        "
"        <div class='nav'>"
"            <a href='/'>← Back to Dashboard</a>"
"        </div>"
"    </div>"
"    "
"    <script>"
"        // Общая функция для загрузки"
"        function setupUpload(formId, fileId, progressId, barId, statusId, url, label) {"
"            const form = document.getElementById(formId);"
"            const progress = document.getElementById(progressId);"
"            const bar = document.getElementById(barId);"
"            const status = document.getElementById(statusId);"
"            "
"            form.onsubmit = async (e) => {"
"                e.preventDefault();"
"                "
"                const fileInput = document.getElementById(fileId);"
"                const file = fileInput.files[0];"
"                "
"                if (!file) {"
"                    showStatus(status, 'Please select a file', 'error');"
"                    return;"
"                }"
"                "
"                if (!file.name.endsWith('.bin')) {"
"                    showStatus(status, 'Only .bin files are accepted', 'error');"
"                    return;"
"                }"
"                "
"                const formData = new FormData();"
"                formData.append('firmware', file);"
"                "
"                const xhr = new XMLHttpRequest();"
"                "
"                // Прогресс загрузки"
"                xhr.upload.onprogress = (event) => {"
"                    if (event.lengthComputable) {"
"                        const percent = Math.round((event.loaded / event.total) * 100);"
"                        bar.style.width = percent + '%';"
"                        progress.style.display = 'block';"
"                        showStatus(status, 'Uploading: ' + percent + '% (' + formatSize(event.loaded) + ' / ' + formatSize(event.total) + ')', '');"
"                    }"
"                };"
"                "
"                // Завершение"
"                xhr.onload = () => {"
"                    if (xhr.status === 200) {"
"                        showStatus(status, '✅ Update successful! Rebooting...', 'success');"
"                        bar.style.width = '100%';"
"                        "
"                        // Обратный отсчет"
"                        let countdown = 3;"
"                        const interval = setInterval(() => {"
"                            if (countdown <= 0) {"
"                                clearInterval(interval);"
"                                location.reload();"
"                            } else {"
"                                showStatus(status, '✅ Update successful! Rebooting in ' + countdown + 's...', 'success');"
"                                countdown--;"
"                            }"
"                        }, 1000);"
"                        "
"                        setTimeout(() => { location.reload(); }, 8000);"
"                    } else {"
"                        showStatus(status, '❌ Error: Server returned ' + xhr.status, 'error');"
"                        bar.style.width = '0%';"
"                    }"
"                };"
"                "
"                // Ошибка сети"
"                xhr.onerror = () => {"
"                    showStatus(status, '❌ Network error. Check connection.', 'error');"
"                    bar.style.width = '0%';"
"                };"
"                "
"                // Таймаут"
"                xhr.timeout = 120000;"
"                xhr.ontimeout = () => {"
"                    showStatus(status, '❌ Timeout. File may be too large.', 'error');"
"                    bar.style.width = '0%';"
"                };"
"                "
"                xhr.open('POST', url, true);"
"                xhr.send(formData);"
"            };"
"        }"
"        "
"        function showStatus(element, message, type) {"
"            element.innerHTML = message;"
"            element.style.display = 'block';"
"            element.className = 'status ' + type;"
"        }"
"        "
"        function formatSize(bytes) {"
"            if (bytes < 1024) return bytes + ' B';"
"            if (bytes < 1048576) return (bytes / 1024).toFixed(1) + ' KB';"
"            return (bytes / 1048576).toFixed(2) + ' MB';"
"        }"
"        "
"        // Инициализация обеих форм"
"        setupUpload('firmwareForm', 'firmwareFile', 'firmwareProgress', 'firmwareBar', 'firmwareStatus', '/ota/update', 'Firmware');"
"        setupUpload('spiffsForm', 'spiffsFile', 'spiffsProgress', 'spiffsBar', 'spiffsStatus', '/ota/spiffs', 'SPIFFS');"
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
    
    ESP_LOGI(OTA_TAG, "Starting Firmware OTA update, size: %d bytes", total_size);
    
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL) {
        ESP_LOGE(OTA_TAG, "No OTA partition found");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "Writing to partition: %s", update_partition->label);
    
    esp_ota_handle_t ota_handle;
    esp_err_t ret = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &ota_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_begin failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    while (received < total_size) {
        int remaining = total_size - received;
        int to_read = (remaining < sizeof(buf)) ? remaining : sizeof(buf);
        
        int read_len = httpd_req_recv(req, buf, to_read);
        if (read_len <= 0) {
            if (read_len == HTTPD_SOCK_ERR_TIMEOUT) continue;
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
        
        if (received % 102400 == 0 || received == total_size) {
            ESP_LOGI(OTA_TAG, "Firmware progress: %d/%d bytes (%d%%)", 
                     received, total_size, (received * 100) / total_size);
        }
    }
    
    ret = esp_ota_end(ota_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_end failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ret = esp_ota_set_boot_partition(update_partition);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "Firmware OTA update successful! Rebooting...");
    httpd_resp_sendstr(req, "OK");
    
    vTaskDelay(2000 / portTICK_PERIOD_MS);
    esp_restart();
    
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
    
    const esp_partition_t *spiffs_partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
    
    if (spiffs_partition == NULL) {
        ESP_LOGE(OTA_TAG, "SPIFFS partition not found!");
        free(buf);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Отмонтируем SPIFFS
    esp_err_t ret = esp_vfs_spiffs_unregister(spiffs_partition->label);
    if (ret != ESP_OK) {
        ESP_LOGW(OTA_TAG, "SPIFFS unmount: %s", esp_err_to_name(ret));
    }
    
    // Стираем раздел
    ret = esp_partition_erase_range(spiffs_partition, 0, spiffs_partition->size);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "Failed to erase SPIFFS: %s", esp_err_to_name(ret));
        free(buf);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Записываем данные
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