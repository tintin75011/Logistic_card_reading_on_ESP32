#include "esp_log.h"
#include "esp_err.h"
#include "nvs_flash.h"

#include "app_config.h"
#include "camera_service.h"
#include "wifi_ap.h"
#include "qr_reader.h"
#include "web_server.h"

static const char *TAG = "main";

static void nvs_init(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
}

void app_main(void)
{
    nvs_init();
    ESP_ERROR_CHECK(camera_service_init());
    wifi_ap_start(APP_AP_SSID, APP_AP_PASS, APP_AP_CHANNEL, APP_AP_MAX_CONN);
    ESP_ERROR_CHECK(qr_reader_start());
    ESP_ERROR_CHECK(web_server_start());
    ESP_LOGI(TAG, "Prêt : page http://192.168.4.1/  flux http://192.168.4.1:81/stream");
}