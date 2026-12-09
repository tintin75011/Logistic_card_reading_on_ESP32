#pragma once

#include "esp_err.h"
#include "esp_camera.h"

/* Initialise la caméra (AI-Thinker ESP32-CAM, JPEG VGA) et règle le capteur. */
esp_err_t camera_service_init(void);

/* Récupère une image. À rendre IMPÉRATIVEMENT avec camera_service_return_frame(). */
camera_fb_t *camera_service_get_frame(void);

void camera_service_return_frame(camera_fb_t *fb);