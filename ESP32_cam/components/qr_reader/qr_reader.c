#include "qr_reader.h"

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "jpeg_decoder.h"   /* espressif/esp_jpeg */
#include "quirc.h"          /* espressif/quirc */

#include "camera_service.h"

static const char *TAG = "qr_reader";

static SemaphoreHandle_t s_mutex;
static qr_result_t       s_last;
static bool              s_found;       /* un QR a été décodé pendant l'analyse en cours */

static struct quirc      *s_qr;
static struct quirc_code *s_code;
static struct quirc_data *s_data;

static uint8_t *s_rgb;          /* image RGB888 décodée (PSRAM) */
static size_t   s_rgb_cap;
static int      s_qr_w, s_qr_h;

static uint8_t *s_jpeg;         /* copie du JPEG (PSRAM) : rend la caméra au plus vite */
static size_t   s_jpeg_cap;

static const esp_jpeg_image_scale_t k_scales[] = {
    JPEG_IMAGE_SCALE_0, JPEG_IMAGE_SCALE_1_2, JPEG_IMAGE_SCALE_1_4, JPEG_IMAGE_SCALE_1_8,
};

static void publish(const struct quirc_data *d)
{
    int64_t now = esp_timer_get_time();
    s_found = true;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    size_t len = d->payload_len;
    if (len > QR_READER_TEXT_MAX - 1) {
        len = QR_READER_TEXT_MAX - 1;
    }
    bool same = (s_last.counter > 0) &&
                (strlen(s_last.text) == len) &&
                (memcmp(s_last.text, d->payload, len) == 0);
    bool still_recent = (now - s_last.last_seen_us) < (int64_t)QR_READER_REPEAT_MS * 1000;

    if (!(same && still_recent)) {
        memcpy(s_last.text, d->payload, len);
        s_last.text[len] = '\0';
        s_last.counter++;
        ESP_LOGI(TAG, "QR #%u : %s", (unsigned)s_last.counter, s_last.text);
    }
    s_last.last_seen_us = now;
    xSemaphoreGive(s_mutex);
}

/* Une analyse complète. Retourne le temps de décodage (µs), ou -1 en cas d'erreur. */
static int64_t scan_once(void)
{
    int64_t t0 = esp_timer_get_time();

    camera_fb_t *fb = camera_service_get_frame();
    if (!fb) {
        return -1;
    }

    /* Copie le JPEG puis rend IMMÉDIATEMENT l'image au pool caméra. Sans cela
     * le lecteur QR garde un des 3 buffers du pool pendant tout son décodage
     * (plusieurs centaines de ms), ce qui réduit d'autant la réserve du flux. */
    if (fb->len > s_jpeg_cap) {
        heap_caps_free(s_jpeg);
        s_jpeg = heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_jpeg_cap = s_jpeg ? fb->len : 0;
        if (!s_jpeg) {
            ESP_LOGE(TAG, "Pas assez de PSRAM pour la copie JPEG (%u octets)", (unsigned)fb->len);
            camera_service_return_frame(fb);
            return -1;
        }
    }
    memcpy(s_jpeg, fb->buf, fb->len);
    size_t jpeg_len = fb->len;
    int fb_w = fb->width, fb_h = fb->height;
    camera_service_return_frame(fb);

    /* Buffer RGB dimensionné d'après la 1re image reçue */
    int shift = QR_READER_SCALE_SHIFT;
    size_t need = (size_t)((fb_w + (1 << shift) - 1) >> shift) *
                  (size_t)((fb_h + (1 << shift) - 1) >> shift) * 3;
    if (need > s_rgb_cap) {
        heap_caps_free(s_rgb);
        s_rgb = heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_rgb_cap = s_rgb ? need : 0;
        if (!s_rgb) {
            ESP_LOGE(TAG, "Pas assez de PSRAM pour %u octets", (unsigned)need);
            return -1;
        }
    }

    /* 1. JPEG -> RGB888 (réduit), depuis la copie (la caméra est déjà libérée) */
    esp_jpeg_image_cfg_t cfg = {
        .indata = s_jpeg,
        .indata_size = jpeg_len,
        .outbuf = s_rgb,
        .outbuf_size = s_rgb_cap,
        .out_format = JPEG_IMAGE_FORMAT_RGB888,
        .out_scale = k_scales[shift],
    };
    esp_jpeg_image_output_t out = { 0 };
    esp_err_t err = esp_jpeg_decode(&cfg, &out);
    int64_t ta = esp_timer_get_time();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Décodage JPEG : %s", esp_err_to_name(err));
        return -1;
    }

    /* 2. RGB888 -> niveaux de gris, directement dans le buffer de quirc */
    if (out.width != s_qr_w || out.height != s_qr_h) {
        if (quirc_resize(s_qr, out.width, out.height) < 0) {
            ESP_LOGE(TAG, "quirc_resize(%d,%d) a échoué", out.width, out.height);
            return -1;
        }
        s_qr_w = out.width;
        s_qr_h = out.height;
    }
    uint8_t *gray = quirc_begin(s_qr, NULL, NULL);
    const uint8_t *p = s_rgb;
    for (int i = 0, n = s_qr_w * s_qr_h; i < n; i++, p += 3) {
        gray[i] = (uint8_t)((77 * p[0] + 150 * p[1] + 29 * p[2]) >> 8);
    }

    int64_t tb = esp_timer_get_time();

    /* 3. Détection + décodage */
    quirc_end(s_qr);
    int64_t tc = esp_timer_get_time();
    int count = quirc_count(s_qr);
    for (int i = 0; i < count; i++) {
        quirc_extract(s_qr, i, s_code);
        if (quirc_decode(s_code, s_data) == QUIRC_SUCCESS) {
            publish(s_data);
        }
    }
    int64_t td = esp_timer_get_time();

    if (count > 0 || (td - t0) > 1000000) {
        ESP_LOGI(TAG, "capture+jpeg %lld ms | gris %lld ms | quirc_end %lld ms (%d candidat(s)) | decodage %lld ms",
                 (long long)((ta - t0) / 1000), (long long)((tb - ta) / 1000),
                 (long long)((tc - tb) / 1000), count, (long long)((td - tc) / 1000));
    }
    return td - t0;
}

static void qr_task(void *arg)
{
    int64_t last_report = esp_timer_get_time();
    int64_t t_sum = 0;
    int ok = 0;

    while (true) {
        int64_t dt = scan_once();

        xSemaphoreTake(s_mutex, portMAX_DELAY);
        s_last.scans++;
        xSemaphoreGive(s_mutex);

        if (dt >= 0) {
            t_sum += dt;
            ok++;
        }
        int64_t now = esp_timer_get_time();
        if (now - last_report > 5000000) {
            if (ok > 0) {
                ESP_LOGI(TAG, "%.1f analyses/s | %lld ms par analyse",
                         ok * 1e6 / (now - last_report), (long long)(t_sum / ok / 1000));
            }
            ok = 0; t_sum = 0; last_report = now;
        }
        /* Limite la part de CPU et de bande passante PSRAM prise au flux vidéo :
         * on dort au moins DUTY_RATIO fois la durée de l'analyse, et plus
         * longtemps encore tant qu'un QR déjà lu reste devant la caméra. */
        int64_t pause_ms = QR_READER_PERIOD_MS;
        if (dt > 0 && (dt / 1000) * QR_READER_DUTY_RATIO > pause_ms) {
            pause_ms = (dt / 1000) * QR_READER_DUTY_RATIO;
        }
        if (pause_ms > QR_READER_MAX_PAUSE_MS) pause_ms = QR_READER_MAX_PAUSE_MS;
        if (s_found) {
            if (pause_ms < QR_READER_COOLDOWN_MS) pause_ms = QR_READER_COOLDOWN_MS;
            s_found = false;
        }
        vTaskDelay(pdMS_TO_TICKS(pause_ms));
    }
}

esp_err_t qr_reader_start(void)
{
    s_mutex = xSemaphoreCreateMutex();
    s_qr    = quirc_new();
    s_code  = heap_caps_malloc(sizeof(*s_code), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_data  = heap_caps_malloc(sizeof(*s_data), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_mutex || !s_qr || !s_code || !s_data) {
        ESP_LOGE(TAG, "Allocation impossible");
        return ESP_ERR_NO_MEM;
    }

    /* Pile généreuse : le décodage quirc utilise de gros tableaux locaux.
     * Cœur 1 : le Wi-Fi tourne sur le cœur 0.
     * Priorité 1 (> IDLE) : la tâche dispose de tout le temps CPU que les tâches
     * HTTP (priorité 5) lui laissent. Attention : IDLE1 EST surveillée par le
     * task watchdog (CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1=y, 5 s) — les
     * phases de calcul (quirc_end) doivent rester très en dessous. */
    BaseType_t ok = xTaskCreatePinnedToCore(qr_task, "qr_reader", 16384, NULL, 1, NULL, 1);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

bool qr_reader_get_last(qr_result_t *out)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_last;
    xSemaphoreGive(s_mutex);
    return out->counter > 0;
}