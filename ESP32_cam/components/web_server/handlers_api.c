#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"

#include "camera_service.h"
#include "qr_reader.h"
#include "handlers.h"

/* Échappe une chaîne pour l'insérer dans un JSON. dst est toujours terminé par NUL. */
static size_t json_escape(const char *src, char *dst, size_t dst_size)
{
    size_t n = 0;
    for (; *src; src++) {
        unsigned char c = (unsigned char)*src;
        char tmp[8];
        const char *esc = NULL;

        switch (c) {
        case '"':  esc = "\\\""; break;
        case '\\': esc = "\\\\"; break;
        case '\n': esc = "\\n";  break;
        case '\r': esc = "\\r";  break;
        case '\t': esc = "\\t";  break;
        default:
            if (c < 0x20) {
                snprintf(tmp, sizeof(tmp), "\\u%04x", c);
                esc = tmp;
            }
        }
        if (esc) {
            size_t l = strlen(esc);
            if (n + l >= dst_size) break;
            memcpy(dst + n, esc, l);
            n += l;
        } else {
            if (n + 1 >= dst_size) break;
            dst[n++] = (char)c;
        }
    }
    dst[n] = '\0';
    return n;
}

// GET /capture  -> une seule image JPEG
esp_err_t capture_handler(httpd_req_t *req)
{
    camera_fb_t *fb = camera_service_get_frame();
    if (!fb) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
    esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
    camera_service_return_frame(fb);
    return res;
}

// GET /qr  -> {"has_result":bool,"counter":n,"scans":n,"age_ms":n,"text":"..."}
esp_err_t qr_handler(httpd_req_t *req)
{
    qr_result_t r;
    bool has = qr_reader_get_last(&r);

    size_t esc_cap = 6 * QR_READER_TEXT_MAX + 1;   /* pire cas : tout en \u00XX */
    char *esc = malloc(esc_cap);
    if (!esc) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    esc[0] = '\0';
    long long age_ms = -1;
    if (has) {
        json_escape(r.text, esc, esc_cap);
        age_ms = (esp_timer_get_time() - r.last_seen_us) / 1000;
    }

    char head[128];
    int hlen = snprintf(head, sizeof(head),
        "{\"has_result\":%s,\"counter\":%u,\"scans\":%u,\"age_ms\":%lld,\"text\":\"",
        has ? "true" : "false", (unsigned)r.counter, (unsigned)r.scans, age_ms);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send_chunk(req, head, hlen);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, esc, HTTPD_RESP_USE_STRLEN);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, "\"}", 2);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, NULL, 0);
    free(esc);
    return res;
}