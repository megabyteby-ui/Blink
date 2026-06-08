#include "ota_manager.h"
#include "config.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_http_server.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *OTA_TAG = "OTA";

// Функция для перезагрузки
static void reboot_task(void *param)
{
    vTaskDelay(100 / portTICK_PERIOD_MS);
    ESP_LOGI(OTA_TAG, "Rebooting now...");
    esp_restart();
}

// GET обработчик - страница загрузки
esp_err_t ota_update_get_handler(httpd_req_t *req)
{
    const char *OTA_HTML = 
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
    "        .container { max-width: 600px; margin: 0 auto; }"
    "        h1 {"
    "            text-align: center;"
    "            color: #a6e22e;"
    "            margin-bottom: 30px;"
    "        }"
    "        .card {"
    "            background: rgba(39, 40, 34, 0.95);"
    "            border-radius: 15px;"
    "            padding: 25px;"
    "            border: 1px solid rgba(166, 226, 46, 0.2);"
    "        }"
    "        .card h2 {"
    "            color: #f92672;"
    "            margin-bottom: 15px;"
    "            padding-left: 10px;"
    "            border-left: 3px solid #a6e22e;"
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
    "        input[type='file']:hover { border-color: #a6e22e; }"
    "        .btn {"
    "            padding: 12px 30px;"
    "            font-size: 15px;"
    "            font-weight: bold;"
    "            border: none;"
    "            border-radius: 25px;"
    "            cursor: pointer;"
    "            width: 100%;"
    "            margin-top: 10px;"
    "            background: linear-gradient(135deg, #a6e22e 0%, #7cb518 100%);"
    "            color: #1e1f1c;"
    "            transition: all 0.3s ease;"
    "        }"
    "        .btn:hover {"
    "            transform: translateY(-2px);"
    "            box-shadow: 0 5px 20px rgba(166, 226, 46, 0.4);"
    "        }"
    "        .btn:disabled {"
    "            opacity: 0.5;"
    "            cursor: not-allowed;"
    "            transform: none;"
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
    "            background: linear-gradient(90deg, #a6e22e, #7cb518);"
    "            border-radius: 10px;"
    "            transition: width 0.3s;"
    "        }"
    "        .status {"
    "            margin-top: 10px;"
    "            padding: 10px;"
    "            border-radius: 8px;"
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
    "        .nav { text-align: center; margin-top: 20px; }"
    "        .nav a { color: #66d9ef; text-decoration: none; }"
    "        .nav a:hover { text-decoration: underline; }"
    "    </style>"
    "</head>"
    "<body>"
    "    <div class='container'>"
    "        <h1>📦 OTA Firmware Update</h1>"
    "        <div class='card'>"
    "            <h2>Select Firmware File</h2>"
    "            <input type='file' id='fileInput' accept='.bin'>"
    "            <button class='btn' id='uploadBtn' onclick='uploadFirmware()'>⬆ Upload & Update</button>"
    "            <div class='progress' id='progress'><div class='progress-bar' id='progressBar'></div></div>"
    "            <div class='status' id='status'></div>"
    "        </div>"
    "        <div class='nav'>"
    "            <a href='/'>← Back to Dashboard</a>"
    "        </div>"
    "    </div>"
    "    <script>"
    "        async function uploadFirmware() {"
    "            const fileInput = document.getElementById('fileInput');"
    "            const file = fileInput.files[0];"
    "            "
    "            if (!file) {"
    "                showStatus('Please select a firmware file (.bin)', 'error');"
    "                return;"
    "            }"
    "            "
    "            if (!file.name.endsWith('.bin')) {"
    "                showStatus('Only .bin files are accepted', 'error');"
    "                return;"
    "            }"
    "            "
    "            const btn = document.getElementById('uploadBtn');"
    "            btn.disabled = true;"
    "            btn.textContent = 'Uploading...';"
    "            "
    "            const progress = document.getElementById('progress');"
    "            const progressBar = document.getElementById('progressBar');"
    "            progress.style.display = 'block';"
    "            "
    "            const xhr = new XMLHttpRequest();"
    "            "
    "            xhr.upload.onprogress = (event) => {"
    "                if (event.lengthComputable) {"
    "                    const percent = Math.round((event.loaded / event.total) * 100);"
    "                    progressBar.style.width = percent + '%';"
    "                    showStatus(`Uploading: ${percent}% (${formatSize(event.loaded)} / ${formatSize(event.total)})`, '');"
    "                }"
    "            };"
    "            "
    "            xhr.onload = () => {"
    "                if (xhr.status === 200) {"
    "                    showStatus('✅ Update successful! Rebooting in 3 seconds...', 'success');"
    "                    progressBar.style.width = '100%';"
    "                    setTimeout(() => { location.reload(); }, 3000);"
    "                } else {"
    "                    showStatus(`❌ Error: Server returned ${xhr.status}`, 'error');"
    "                    btn.disabled = false;"
    "                    btn.textContent = '⬆ Upload & Update';"
    "                }"
    "            };"
    "            "
    "            xhr.onerror = () => {"
    "                showStatus('❌ Network error. Check connection.', 'error');"
    "                btn.disabled = false;"
    "                btn.textContent = '⬆ Upload & Update';"
    "            };"
    "            "
    "            xhr.open('POST', '/ota/update', true);"
    "            xhr.setRequestHeader('Content-Type', 'application/octet-stream');"
    "            xhr.send(file);"
    "        }"
    "        "
    "        function showStatus(message, type) {"
    "            const statusDiv = document.getElementById('status');"
    "            statusDiv.innerHTML = message;"
    "            statusDiv.style.display = 'block';"
    "            statusDiv.className = 'status ' + type;"
    "        }"
    "        "
    "        function formatSize(bytes) {"
    "            if (bytes < 1024) return bytes + ' B';"
    "            if (bytes < 1048576) return (bytes / 1024).toFixed(1) + ' KB';"
    "            return (bytes / 1048576).toFixed(2) + ' MB';"
    "        }"
    "    </script>"
    "</body>"
    "</html>";
    
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, OTA_HTML, strlen(OTA_HTML));
    return ESP_OK;
}

// POST обработчик для прямого приема бинарных данных
esp_err_t ota_update_post_handler(httpd_req_t *req)
{
    char buf[1024];
    int received = 0;
    int total_size = req->content_len;
    int written = 0;
    
    ESP_LOGI(OTA_TAG, "========================================");
    ESP_LOGI(OTA_TAG, "Starting Firmware OTA update");
    ESP_LOGI(OTA_TAG, "Content length: %d bytes", total_size);
    
    // Проверка минимального размера
    if (total_size < 100000) {
        ESP_LOGE(OTA_TAG, "File too small (%d bytes). Expected firmware.bin", total_size);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File too small");
        return ESP_FAIL;
    }
    
    // Получаем OTA раздел
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL) {
        ESP_LOGE(OTA_TAG, "No OTA partition found");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "Target partition: %s (size: %lu bytes)", 
             update_partition->label, (unsigned long)update_partition->size);
    
    // Проверка размера
    if (total_size > update_partition->size) {
        ESP_LOGE(OTA_TAG, "File too big! %d > %lu", total_size, (unsigned long)update_partition->size);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File too big for partition");
        return ESP_FAIL;
    }
    
    // Начинаем OTA
    esp_ota_handle_t ota_handle;
    esp_err_t ret = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &ota_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_begin failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Проверяем первые 4 байта для magic byte
    int first_read = httpd_req_recv(req, buf, sizeof(buf));
    if (first_read > 0) {
        ESP_LOGI(OTA_TAG, "First bytes: %02X %02X %02X %02X", 
                 (uint8_t)buf[0], (uint8_t)buf[1], (uint8_t)buf[2], (uint8_t)buf[3]);
        
        // Проверка magic byte ESP32 (0xE9)
        if ((uint8_t)buf[0] != 0xE9) {
            ESP_LOGE(OTA_TAG, "Invalid magic byte! Expected 0xE9, got 0x%02X", (uint8_t)buf[0]);
            ESP_LOGE(OTA_TAG, "Make sure you're uploading the correct firmware.bin file");
            esp_ota_abort(ota_handle);
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid firmware file");
            return ESP_FAIL;
        }
        
        // Записываем первый блок
        ret = esp_ota_write(ota_handle, buf, first_read);
        if (ret != ESP_OK) {
            ESP_LOGE(OTA_TAG, "First write failed: %s", esp_err_to_name(ret));
            esp_ota_abort(ota_handle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        written = first_read;
        received = first_read;
    }
    
    // Продолжаем прием остальных данных
    while (received < total_size) {
        int remaining = total_size - received;
        int to_read = (remaining < sizeof(buf)) ? remaining : sizeof(buf);
        
        int read_len = httpd_req_recv(req, buf, to_read);
        if (read_len <= 0) {
            if (read_len == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            ESP_LOGE(OTA_TAG, "Socket error at %d/%d", received, total_size);
            esp_ota_abort(ota_handle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        ret = esp_ota_write(ota_handle, buf, read_len);
        if (ret != ESP_OK) {
            ESP_LOGE(OTA_TAG, "Write failed at %d/%d: %s", received, total_size, esp_err_to_name(ret));
            esp_ota_abort(ota_handle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        written += read_len;
        received += read_len;
        
        // Логируем прогресс
        if (written % (100 * 1024) == 0 || written == total_size) {
            int percent = (written * 100) / total_size;
            ESP_LOGI(OTA_TAG, "Progress: %d/%d bytes (%d%%)", written, total_size, percent);
            vTaskDelay(1); // Даем время watchdog
        }
    }
    
    ESP_LOGI(OTA_TAG, "Total written: %d bytes", written);
    
    // Завершаем OTA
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
    
    // Даем время на отправку ответа
    vTaskDelay(1000 / portTICK_PERIOD_MS);
    
    // Перезагружаемся
    xTaskCreate(reboot_task, "reboot_task", 2048, NULL, 1, NULL);
    
    return ESP_OK;
}

// SPIFFS обработчик (можно реализовать позже)
esp_err_t ota_spiffs_post_handler(httpd_req_t *req)
{
    ESP_LOGI(OTA_TAG, "SPIFFS update not implemented");
    httpd_resp_sendstr(req, "SPIFFS update not available");
    return ESP_OK;
}