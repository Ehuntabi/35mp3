/* Protocolo de streaming de audio movil -> 35mp3 por BLE.
 *
 * UUIDs (cadena canonica; hay que invertir los bytes para NimBLE):
 *   servicio: 35b30000-6d70-4335-8000-35356d703335
 *   control:  35b30001-6d70-4335-8000-35356d703335   escritura + notificacion
 *   audio:    35b30002-6d70-4335-8000-35356d703335   escritura sin respuesta
 *
 * Control movil -> 35mp3 (escritura con respuesta):
 *   [0x01, codec, rate_lo, rate_1, rate_2, rate_3]  START (codec 1 = IMA ADPCM)
 *   [0x02]                                          STOP
 *
 * Control 35mp3 -> movil (notificacion):
 *   [0x80, rate_lo, rate_1, rate_2, rate_3]         STARTED (tras preparar I2S)
 *   [0x81]                                          STOPPED (stream terminado)
 *   [0x10]                                          PLAY/PAUSA (teclas multimedia)
 *   [0x11]                                          SIGUIENTE
 *   [0x12]                                          ANTERIOR
 *
 * Audio (escritura sin respuesta): flujo continuo IMA ADPCM (ver adpcm.h).
 * El movil no envia audio hasta recibir STARTED; cada escritura lleva como
 * maximo BLE_AUDIO_CHUNK bytes y el primer paquete incluye la cabecera de 4.
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

#define BLE_PROTO_NAME "35mp3"
#define BLE_PROTO_SVC_UUID   "35b30000-6d70-4335-8000-35356d703335"
#define BLE_PROTO_CTRL_UUID  "35b30001-6d70-4335-8000-35356d703335"
#define BLE_PROTO_AUDIO_UUID "35b30002-6d70-4335-8000-35356d703335"

#define BLE_CTRL_OP_START       0x01
#define BLE_CTRL_OP_STOP        0x02
#define BLE_EVT_STARTED         0x80
#define BLE_EVT_STOPPED         0x81
#define BLE_EVT_KEY_PLAY_PAUSE  0x10
#define BLE_EVT_KEY_NEXT        0x11
#define BLE_EVT_KEY_PREV        0x12

#define BLE_CODEC_IMA_ADPCM     1
#define BLE_RATE_44100          44100u
#define BLE_RATE_48000          48000u
#define BLE_AUDIO_CHUNK         512u

typedef enum {
    BLE_CTRL_PARSE_OK = 0,
    BLE_CTRL_PARSE_INVALID,
} ble_ctrl_parse_t;

typedef enum {
    BLE_CTRL_NONE = 0,
    BLE_CTRL_START,
    BLE_CTRL_STOP,
} ble_ctrl_op_t;

typedef struct {
    ble_ctrl_op_t op;
    uint32_t rate;
} ble_ctrl_msg_t;

/* Parsea una escritura al caracteristico de control. */
static inline ble_ctrl_parse_t ble_proto_parse_ctrl(const uint8_t *data, size_t len,
                                                    ble_ctrl_msg_t *out)
{
    if (!data || !out || len < 1) return BLE_CTRL_PARSE_INVALID;
    if (data[0] == BLE_CTRL_OP_STOP) {
        if (len != 1) return BLE_CTRL_PARSE_INVALID;
        out->op = BLE_CTRL_STOP;
        out->rate = 0;
        return BLE_CTRL_PARSE_OK;
    }
    if (data[0] == BLE_CTRL_OP_START) {
        if (len != 6 || data[1] != BLE_CODEC_IMA_ADPCM) return BLE_CTRL_PARSE_INVALID;
        uint32_t rate = (uint32_t)data[2] | ((uint32_t)data[3] << 8) |
                        ((uint32_t)data[4] << 16) | ((uint32_t)data[5] << 24);
        if (rate != BLE_RATE_44100 && rate != BLE_RATE_48000) return BLE_CTRL_PARSE_INVALID;
        out->op = BLE_CTRL_START;
        out->rate = rate;
        return BLE_CTRL_PARSE_OK;
    }
    return BLE_CTRL_PARSE_INVALID;
}
