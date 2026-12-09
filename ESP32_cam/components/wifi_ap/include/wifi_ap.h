#pragma once

#include <stdint.h>

/* Démarre le Wi-Fi en point d'accès (IP 192.168.4.1).
 * Mot de passe < 8 caractères ou NULL => réseau ouvert. */
void wifi_ap_start(const char *ssid, const char *password,
                   uint8_t channel, uint8_t max_conn);