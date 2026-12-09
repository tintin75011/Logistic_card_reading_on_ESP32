#include "web_server.h"
#include "handlers.h"
#include "esp_log.h"
#include "gpio_control.h"
static const char *TAG = "web_server";

/* index.html embarqué (EMBED_FILES) */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)index_html_start,
                           index_html_end - index_html_start);
}
esp_err_t web_server_start(void)
{
    /* --- Serveur "pages et API" : port 80 --- */
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.stack_size = 8192;
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;

    if (gpio_control_init() != ESP_OK) {
        ESP_LOGE(TAG, "Échec de l'init GPIO");
        return ESP_FAIL;
    }

    httpd_handle_t page_srv = NULL;
    esp_err_t err = httpd_start(&page_srv, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Échec du serveur port 80 : %s", esp_err_to_name(err));
        return err;
    }
    httpd_uri_t index_uri   = { .uri = "/",        .method = HTTP_GET, .handler = index_handler };
    httpd_uri_t qr_uri      = { .uri = "/qr",      .method = HTTP_GET, .handler = qr_handler };
    httpd_uri_t capture_uri = { .uri = "/capture", .method = HTTP_GET, .handler = capture_handler };
        httpd_uri_t gpio_uri = { .uri = "/gpio", .method = HTTP_GET, .handler = gpio_handler };
    httpd_register_uri_handler(page_srv, &gpio_uri);
    httpd_register_uri_handler(page_srv, &index_uri);
    httpd_register_uri_handler(page_srv, &qr_uri);
    httpd_register_uri_handler(page_srv, &capture_uri);

    /* --- Serveur "flux vidéo" : port 81 (ctrl_port différent obligatoire) --- */
    httpd_config_t scfg = HTTPD_DEFAULT_CONFIG();
    scfg.server_port = 81;
    scfg.ctrl_port = cfg.ctrl_port + 1;
    scfg.stack_size = 8192;
    scfg.max_open_sockets = 2;

    httpd_handle_t stream_srv = NULL;
    err = httpd_start(&stream_srv, &scfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Échec du serveur port 81 : %s", esp_err_to_name(err));
        return err;
    }
    httpd_uri_t stream_uri = { .uri = "/stream", .method = HTTP_GET, .handler = stream_handler };
    httpd_register_uri_handler(stream_srv, &stream_uri);

    ESP_LOGI(TAG, "Serveurs HTTP démarrés (80 : page/API, 81 : flux)");
    return ESP_OK;
}