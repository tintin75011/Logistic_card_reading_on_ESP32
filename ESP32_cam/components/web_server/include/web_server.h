#pragma once

#include "esp_err.h"

/* Démarre deux serveurs HTTP :
 *   port 80 : /  (page), /qr (JSON), /capture (JPEG)
 *   port 81 : /stream (MJPEG, bloque le serveur tant qu'un client est connecté) */
esp_err_t web_server_start(void);