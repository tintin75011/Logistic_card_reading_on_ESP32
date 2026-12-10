#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"

#include "camera_service.h"
#include "qr_reader.h"
#include "handlers.h"
#include "gpio_control.h"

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
/* Extrait la valeur d'une clé dans une query string "k1=v1&k2=v2". */
static esp_err_t query_get_value(const char *query, const char *key, char *out, size_t out_len)
{
    size_t klen = strlen(key);
    const char *p = query;
    while (p && *p) {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);
        if (pair_len > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
            size_t vlen = pair_len - klen - 1;
            if (vlen >= out_len) vlen = out_len - 1;
            memcpy(out, p + klen + 1, vlen);
            out[vlen] = '\0';
            return ESP_OK;
        }
        p = amp ? amp + 1 : NULL;
    }
    return ESP_ERR_NOT_FOUND;
}
// GET /gpio?lock=1|0        -> modifie le verrou, répond {"lock":true|false}
// GET /gpio?lock             -> état du verrou
// GET /gpio?pin=1&state=1    -> refusé (403) si le verrou est actif
esp_err_t gpio_handler(httpd_req_t *req)
{
    char query[64];
    char val[8];
    int pin = -1, state = -1;

    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "query manquante");
        return ESP_FAIL;
    }

    /* --- Verrou de sécurité --- */
    if (query_get_value(query, "lock", val, sizeof(val)) == ESP_OK) {
        if (val[0] == '0' || val[0] == '1') {
            gpio_control_lock_set(val[0] == '1');
        }
        bool locked = gpio_control_lock_get();
        char lbody[24];
        int llen = snprintf(lbody, sizeof(lbody), "{\"lock\":%s}",
                            locked ? "true" : "false");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, lbody, llen);
    }

    /* --- Pins --- */
    if (query_get_value(query, "pin", val, sizeof(val)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "parametre 'pin' manquant");
        return ESP_FAIL;
    }
    pin = atoi(val);
    if (!gpio_control_is_supported(pin)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "pin non autorisee");
        return ESP_FAIL;
    }
    if (query_get_value(query, "state", val, sizeof(val)) == ESP_OK) {
        state = atoi(val);
    }

    bool on;
    if (state == 0 || state == 1) {
        if (gpio_control_lock_get()) {
            httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "verrou de securite actif");
            return ESP_FAIL;
        }
        if (gpio_control_set(pin, state == 1) != ESP_OK) {
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        on = (state == 1);
    } else {
        on = gpio_control_get(pin);
    }

    char body[48];
    int len = snprintf(body, sizeof(body), "{\"pin\":%d,\"state\":%s}",
                       pin, on ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body, len);
}