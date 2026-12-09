#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* ---- Réglages (surchargeables avec add_compile_definitions) ---- */

/* Taille max du texte d'un QR (octets, NUL compris). Le texte est tronqué au-delà. */
#ifndef QR_READER_TEXT_MAX
#define QR_READER_TEXT_MAX 512
#endif

/* Réduction du JPEG avant analyse : 0 = 640x480, 1 = 320x240, 2 = 160x120.
 * 1 = rapide ; 0 = lit les petits QR / de plus loin, mais ~4x plus lent. */
#ifndef QR_READER_SCALE_SHIFT
#define QR_READER_SCALE_SHIFT 1
#endif

/* Pause entre deux analyses (laisse respirer le flux vidéo). */
#ifndef QR_READER_PERIOD_MS
#define QR_READER_PERIOD_MS 100
#endif

/* Pause minimale après une analyse = DUTY_RATIO x sa durée (2 => la lecture QR
 * occupe au plus ~1/3 du temps). Plus grand = flux vidéo mieux préservé. */
#ifndef QR_READER_DUTY_RATIO
#define QR_READER_DUTY_RATIO 2
#endif

/* Plafond de la pause calculée ci-dessus. */
#ifndef QR_READER_MAX_PAUSE_MS
#define QR_READER_MAX_PAUSE_MS 1000
#endif

/* Pause après un décodage réussi (le QR est encore devant la caméra). */
#ifndef QR_READER_COOLDOWN_MS
#define QR_READER_COOLDOWN_MS 500
#endif

/* Un même texte revu moins de N ms après est considéré comme le même scan. */
#ifndef QR_READER_REPEAT_MS
#define QR_READER_REPEAT_MS 3000
#endif

typedef struct {
    char     text[QR_READER_TEXT_MAX];
    int64_t  last_seen_us;   /* esp_timer_get_time() de la dernière détection */
    uint32_t counter;        /* +1 à chaque NOUVEAU scan (texte différent ou absent > REPEAT_MS) */
    uint32_t scans;          /* nombre d'images analysées (témoin d'activité) */
} qr_result_t;

/* Lance la tâche d'analyse en arrière-plan. */
esp_err_t qr_reader_start(void);

/* Copie le dernier résultat. Retourne false si aucun QR n'a encore été lu
 * (out->scans reste renseigné). */
bool qr_reader_get_last(qr_result_t *out);