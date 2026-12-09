#include <stdio.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "camera_service.h"
#include "handlers.h"

static const char *TAG = "stream";

#define PART_BOUNDARY "frameboundary1234567890"
static const char *STREAM_CONTENT_TYPE =
    "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;

// GET /stream  -> flux MJPEG
esp_err_t stream_handler(httpd_req_t *req)
{
    esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
    if (res != ESP_OK) return res;
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    int fd = httpd_req_to_sockfd(req);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

    char head[128];
    int64_t last_report = esp_timer_get_time();
    int64_t t_cam = 0, t_net = 0;
    int frames = 0;

    while (true) {
        int64_t t0 = esp_timer_get_time();
        camera_fb_t *fb = camera_service_get_frame();
        int64_t t1 = esp_timer_get_time();
        if (!fb) { res = ESP_FAIL; break; }

        // frontière + en-têtes en UN seul envoi
        size_t hlen = snprintf(head, sizeof(head),
            "\r\n--" PART_BOUNDARY "\r\n"
            "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
            (unsigned)fb->len);
        res = httpd_resp_send_chunk(req, head, hlen);
        if (res == ESP_OK) {
            res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
        }
        size_t len = fb->len;
        camera_service_return_frame(fb);
        int64_t t2 = esp_timer_get_time();
        if (res != ESP_OK) break;

        t_cam += t1 - t0;
        t_net += t2 - t1;
        frames++;
        if (t2 - last_report > 5000000) {
            wifi_sta_list_t sta_list;
            int rssi = 0;
            if (esp_wifi_ap_get_sta_list(&sta_list) == ESP_OK && sta_list.num > 0) {
                rssi = sta_list.sta[0].rssi;
            }
            ESP_LOGI(TAG, "%.1f img/s | attente camera %lld ms | envoi %lld ms | derniere image %u o | RSSI %d dBm",
                     frames * 1e6 / (t2 - last_report),
                     (long long)(t_cam / frames / 1000), (long long)(t_net / frames / 1000),
                     (unsigned)len, rssi);
            frames = 0; t_cam = t_net = 0; last_report = t2;
            ESP_LOGI(TAG, "heap interne libre %u (min %u, plus gros bloc %u)",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    ESP_LOGI(TAG, "Flux terminé");
    return res;
}