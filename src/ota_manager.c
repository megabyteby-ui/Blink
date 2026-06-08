#include "ota_manager.h"
#include "config.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_http_server.h"
#include "esp_partition.h"
#include "esp_spiffs.h"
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
    "    <title>OTA Update Center</title>"
    "    <style>"
    "        * { margin: 0; padding: 0; box-sizing: border-box; }"
    "        body {"
    "            font-family: 'Segoe UI', Arial, sans-serif;"
    "            background: linear-gradient(135deg, #1e1f1c 0%, #272822 100%);"
    "            min-height: 100vh;"
    "            padding: 20px;"
    "            color: #f8f8f2;"
    "        }"
    "        .container { max-width: 700px; margin: 0 auto; }"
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
    "            font-size: 20px;"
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
    "            transition: all 0.3s ease;"
    "        }"
    "        .btn-firmware {"
    "            background: linear-gradient(135deg, #a6e22e 0%, #7cb518 100%);"
    "            color: #1e1f1c;"
    "        }"
    "        .btn-spiffs {"
    "            background: linear-gradient(135deg, #66d9ef 0%, #3498db 100%);"
    "            color: #1e1f1c;"
    "        }"
    "        .btn:hover { transform: translateY(-2px); }"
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
    "            transition: width 0.3s;"
    "        }"
    "        .progress-bar.firmware { background: linear-gradient(90deg, #a6e22e, #7cb518); }"
    "        .progress-bar.spiffs { background: linear-gradient(90deg, #66d9ef, #3498db); }"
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
    "        .divider {"
    "            text-align: center;"
    "            color: #75715e;"
    "            margin: 10px 0;"
    "            font-size: 12px;"
    "        }"
    "        .nav { text-align: center; margin-top: 20px; }"
    "        .nav a { color: #66d9ef; text-decoration: none; }"
    "        .nav a:hover { text-decoration: underline; }"
    "    </style>"
    "</head>"
    "<body>"
    "    <div class='container'>"
    "        <h1>📦 OTA Update Center</h1>"
    "        "
    "        <!-- Firmware Update -->"
    "        <div class='card'>"
    "            <h2>🔧 Firmware Update</h2>"
    "            <p>Upload firmware.bin to update the entire system (code + web interface)</p>"
    "            <input type='file' id='firmwareFile' accept='.bin'>"
    "            <button class='btn btn-firmware' id='firmwareBtn' onclick='uploadFirmware()'>⬆ Upload Firmware</button>"
    "            <div class='progress' id='firmwareProgress'><div class='progress-bar firmware' id='firmwareBar'></div></div>"
    "            <div class='status' id='firmwareStatus'></div>"
    "        </div>"
    "        "
    "        <div class='divider'>— or —</div>"
    "        "
    "        <!-- SPIFFS Update -->"
    "        <div class='card'>"
    "            <h2>📄 Web Files Update (SPIFFS)</h2>"
    "            <p>Upload spiffs.bin to update only HTML/CSS/JS files (faster, no full reboot needed)</p>"
    "            <input type='file' id='spiffsFile' accept='.bin'>"
    "            <button class='btn btn-spiffs' id='spiffsBtn' onclick='uploadSpiffs()'>⬆ Upload SPIFFS</button>"
    "            <div class='progress' id='spiffsProgress'><div class='progress-bar spiffs' id='spiffsBar'></div></div>"
    "            <div class='status' id='spiffsStatus'></div>"
    "        </div>"
    "        "
    "        <div class='nav'>"
    "            <a href='/'>← Back to Dashboard</a>"
    "        </div>"
    "    </div>"
    "    "
    "    <script>"
    "        async function uploadFirmware() {"
    "            const fileInput = document.getElementById('firmwareFile');"
    "            const file = fileInput.files[0];"
    "            if (!file) {"
    "                showStatus('firmwareStatus', 'Please select a firmware file (.bin)', 'error');"
    "                return;"
    "            }"
    "            await uploadFile(file, '/ota/update', 'firmwareBtn', 'firmwareProgress', 'firmwareBar', 'firmwareStatus', 'Firmware');"
    "        }"
    "        "
    "        async function uploadSpiffs() {"
    "            const fileInput = document.getElementById('spiffsFile');"
    "            const file = fileInput.files[0];"
    "            if (!file) {"
    "                showStatus('spiffsStatus', 'Please select a SPIFFS file (.bin)', 'error');"
    "                return;"
    "            }"
    "            await uploadFile(file, '/ota/spiffs', 'spiffsBtn', 'spiffsProgress', 'spiffsBar', 'spiffsStatus', 'SPIFFS');"
    "        }"
    "        "
    "        async function uploadFile(file, url, btnId, progressId, barId, statusId, type) {"
    "            const btn = document.getElementById(btnId);"
    "            const progress = document.getElementById(progressId);"
    "            const progressBar = document.getElementById(barId);"
    "            "
    "            btn.disabled = true;"
    "            btn.textContent = 'Uploading...';"
    "            progress.style.display = 'block';"
    "            "
    "            const xhr = new XMLHttpRequest();"
    "            xhr.upload.onprogress = (event) => {"
    "                if (event.lengthComputable) {"
    "                    const percent = Math.round((event.loaded / event.total) * 100);"
    "                    progressBar.style.width = percent + '%';"
    "                    showStatus(statusId, `Uploading: ${percent}% (${formatSize(event.loaded)} / ${formatSize(event.total)})`, '');"
    "                }"
    "            };"
    "            xhr.onload = () => {"
    "                if (xhr.status === 200) {"
    "                    showStatus(statusId, `✅ ${type} update successful! Rebooting in 3 seconds...`, 'success');"
    "                    progressBar.style.width = '100%';"
    "                    setTimeout(() => { location.reload(); }, 3000);"
    "                } else {"
    "                    showStatus(statusId, `❌ Error: Server returned ${xhr.status}`, 'error');"
    "                    btn.disabled = false;"
    "                    btn.textContent = type === 'Firmware' ? '⬆ Upload Firmware' : '⬆ Upload SPIFFS';"
    "                }"
    "            };"
    "            xhr.onerror = () => {"
    "                showStatus(statusId, '❌ Network error. Check connection.', 'error');"
    "                btn.disabled = false;"
    "                btn.textContent = type === 'Firmware' ? '⬆ Upload Firmware' : '⬆ Upload SPIFFS';"
    "            };"
    "            xhr.open('POST', url, true);"
    "            xhr.setRequestHeader('Content-Type', 'application/octet-stream');"
    "            xhr.send(file);"
    "        }"
    "        "
    "        function showStatus(elementId, message, type) {"
    "            const statusDiv = document.getElementById(elementId);"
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

// POST обработчик для Firmware OTA
esp_err_t ota_update_post_handler(httpd_req_t *req)
{
    char buf[1024];
    int received = 0;
    int total_size = req->content_len;
    int written = 0;
    
    ESP_LOGI(OTA_TAG, "========================================");
    ESP_LOGI(OTA_TAG, "Starting Firmware OTA update");
    ESP_LOGI(OTA_TAG, "Content length: %d bytes", total_size);
    
    if (total_size < 100000) {
        ESP_LOGE(OTA_TAG, "File too small (%d bytes)", total_size);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File too small");
        return ESP_FAIL;
    }
    
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL) {
        ESP_LOGE(OTA_TAG, "No OTA partition found");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "Target partition: %s (size: %lu bytes)", 
             update_partition->label, (unsigned long)update_partition->size);
    
    if (total_size > update_partition->size) {
        ESP_LOGE(OTA_TAG, "File too big!");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File too big");
        return ESP_FAIL;
    }
    
    esp_ota_handle_t ota_handle;
    esp_err_t ret = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &ota_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "esp_ota_begin failed: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Проверка magic byte
    int first_read = httpd_req_recv(req, buf, sizeof(buf));
    if (first_read > 0) {
        if ((uint8_t)buf[0] != 0xE9) {
            ESP_LOGE(OTA_TAG, "Invalid magic byte! Expected 0xE9, got 0x%02X", (uint8_t)buf[0]);
            esp_ota_abort(ota_handle);
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid firmware");
            return ESP_FAIL;
        }
        
        ret = esp_ota_write(ota_handle, buf, first_read);
        if (ret != ESP_OK) {
            esp_ota_abort(ota_handle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        written = first_read;
        received = first_read;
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
            ESP_LOGE(OTA_TAG, "Write failed");
            esp_ota_abort(ota_handle);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        written += read_len;
        received += read_len;
        
        if (written % (100 * 1024) == 0 || written == total_size) {
            ESP_LOGI(OTA_TAG, "Progress: %d/%d bytes (%d%%)", 
                     written, total_size, (written * 100) / total_size);
            vTaskDelay(1);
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
    
    ESP_LOGI(OTA_TAG, "Firmware update successful!");
    httpd_resp_sendstr(req, "OK");
    
    vTaskDelay(1000 / portTICK_PERIOD_MS);
    xTaskCreate(reboot_task, "reboot_task", 2048, NULL, 1, NULL);
    
    return ESP_OK;
}

// POST обработчик для SPIFFS
esp_err_t ota_spiffs_post_handler(httpd_req_t *req)
{
    char buf[1024];
    int received = 0;
    int total_size = req->content_len;
    int written = 0;
    
    ESP_LOGI(OTA_TAG, "========================================");
    ESP_LOGI(OTA_TAG, "Starting SPIFFS update");
    ESP_LOGI(OTA_TAG, "Content length: %d bytes", total_size);
    
    if (total_size < 1024) {
        ESP_LOGE(OTA_TAG, "SPIFFS file too small");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File too small");
        return ESP_FAIL;
    }
    
    // Находим SPIFFS раздел
    const esp_partition_t *spiffs_partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
    
    if (spiffs_partition == NULL) {
        ESP_LOGE(OTA_TAG, "SPIFFS partition not found!");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "SPIFFS partition: %s, size: %lu bytes", 
             spiffs_partition->label, (unsigned long)spiffs_partition->size);
    
    if (total_size > spiffs_partition->size) {
        ESP_LOGE(OTA_TAG, "SPIFFS file too big! %d > %lu", 
                 total_size, (unsigned long)spiffs_partition->size);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File too big");
        return ESP_FAIL;
    }
    
    // Отмонтируем SPIFFS
    esp_err_t ret = esp_vfs_spiffs_unregister(NULL);
    if (ret != ESP_OK) {
        ESP_LOGW(OTA_TAG, "SPIFFS unmount: %s", esp_err_to_name(ret));
    }
    
    // Стираем раздел
    ret = esp_partition_erase_range(spiffs_partition, 0, spiffs_partition->size);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "Failed to erase SPIFFS: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    ESP_LOGI(OTA_TAG, "SPIFFS partition erased");
    
    // Записываем данные
    int offset = 0;
    while (received < total_size) {
        int remaining = total_size - received;
        int to_read = (remaining < sizeof(buf)) ? remaining : sizeof(buf);
        
        int read_len = httpd_req_recv(req, buf, to_read);
        if (read_len <= 0) {
            if (read_len == HTTPD_SOCK_ERR_TIMEOUT) continue;
            ESP_LOGE(OTA_TAG, "Socket error at %d/%d", received, total_size);
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        ret = esp_partition_write(spiffs_partition, offset, buf, read_len);
        if (ret != ESP_OK) {
            ESP_LOGE(OTA_TAG, "Write failed at offset %d: %s", offset, esp_err_to_name(ret));
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        
        offset += read_len;
        written += read_len;
        received += read_len;
        
        if (written % (64 * 1024) == 0 || written == total_size) {
            ESP_LOGI(OTA_TAG, "Progress: %d/%d bytes (%d%%)", 
                     written, total_size, (written * 100) / total_size);
            vTaskDelay(1);
        }
    }
    
    ESP_LOGI(OTA_TAG, "SPIFFS written: %d bytes", written);
    
    // Перемонтируем SPIFFS
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = NULL,
        .max_files = 5,
        .format_if_mount_failed = false
    };
    
    ret = esp_vfs_spiffs_register(&conf);
    if (ret != ESP_OK) {
        ESP_LOGE(OTA_TAG, "Failed to remount SPIFFS: %s", esp_err_to_name(ret));
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Проверяем, что файлы доступны
    size_t total = 0, used = 0;
    ret = esp_spiffs_info(NULL, &total, &used);
    if (ret == ESP_OK) {
        ESP_LOGI(OTA_TAG, "SPIFFS remounted: total=%d, used=%d", total, used);
    }
    
    ESP_LOGI(OTA_TAG, "SPIFFS update successful!");
    httpd_resp_sendstr(req, "OK");
    
    // Перезагружаемся для обновления страниц
    vTaskDelay(1000 / portTICK_PERIOD_MS);
    xTaskCreate(reboot_task, "reboot_task", 2048, NULL, 1, NULL);
    
    return ESP_OK;
}