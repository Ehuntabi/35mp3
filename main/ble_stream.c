/* Receptor BLE (NimBLE) del streaming de audio del movil.
 * Protocolo en ble_proto.h; la decodificacion y la salida I2S son cosa de
 * player.c, que lee del anillo con ble_stream_read(). */
#include "ble_stream.h"
#include "ble_proto.h"
#include "adpcm.h"
#include "player.h"

#include <string.h>
#include <stdatomic.h>

#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "BLE";

#define RING_SIZE (64u * 1024u)
#define LL_PACKET_LEN 251
#define LL_PACKET_TIME 2120

/* UUIDs en orden little-endian para NimBLE (ver ble_proto.h). */
static const ble_uuid128_t s_svc_uuid = BLE_UUID128_INIT(
    0x35, 0x33, 0x70, 0x6d, 0x35, 0x35, 0x00, 0x80,
    0x35, 0x43, 0x70, 0x6d, 0x00, 0x00, 0xb3, 0x35);
static const ble_uuid128_t s_ctrl_uuid = BLE_UUID128_INIT(
    0x35, 0x33, 0x70, 0x6d, 0x35, 0x35, 0x00, 0x80,
    0x35, 0x43, 0x70, 0x6d, 0x01, 0x00, 0xb3, 0x35);
static const ble_uuid128_t s_audio_uuid = BLE_UUID128_INIT(
    0x35, 0x33, 0x70, 0x6d, 0x35, 0x35, 0x00, 0x80,
    0x35, 0x43, 0x70, 0x6d, 0x02, 0x00, 0xb3, 0x35);

static uint8_t *s_ring;
static SemaphoreHandle_t s_lock;
static size_t s_head;
static size_t s_tail;
static size_t s_count;
static int64_t s_last_write_us;
static uint32_t s_dropped;
static uint32_t s_rx_bytes;
static uint16_t s_ctrl_handle;
static uint16_t s_audio_handle;
static uint8_t s_wr_buf[BLE_AUDIO_CHUNK + 16];
static volatile uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static volatile uint8_t s_own_addr_type;
static _Atomic bool s_streaming;

void ble_store_config_init(void);

static void ring_lock(void) { xSemaphoreTake(s_lock, portMAX_DELAY); }
static void ring_unlock(void) { xSemaphoreGive(s_lock); }

static void ring_write(const uint8_t *data, size_t len)
{
    if (!data || len == 0 || !s_lock) return;
    ring_lock();
    if (!atomic_load(&s_streaming)) {
        ring_unlock();
        return;
    }
    s_last_write_us = esp_timer_get_time();
    if (len > RING_SIZE - s_count) {
        s_dropped += (uint32_t)len;
        ring_unlock();
        return;
    }
    size_t first = RING_SIZE - s_head;
    if (first > len) first = len;
    memcpy(s_ring + s_head, data, first);
    if (len > first) memcpy(s_ring, data + first, len - first);
    s_head = (s_head + len) % RING_SIZE;
    s_count += len;
    s_rx_bytes += (uint32_t)len;
    ring_unlock();
}

size_t ble_stream_read(uint8_t *out, size_t max)
{
    if (!out || max == 0 || !s_lock) return 0;
    ring_lock();
    size_t n = s_count < max ? s_count : max;
    if (n > 0) {
        size_t first = RING_SIZE - s_tail;
        if (first > n) first = n;
        memcpy(out, s_ring + s_tail, first);
        if (n > first) memcpy(out + first, s_ring, n - first);
        s_tail = (s_tail + n) % RING_SIZE;
        s_count -= n;
    }
    ring_unlock();
    return n;
}

size_t ble_stream_available(void)
{
    if (!s_lock) return 0;
    ring_lock();
    size_t n = s_count;
    ring_unlock();
    return n;
}

void ble_stream_reset(void)
{
    if (!s_lock) return;
    ring_lock();
    s_head = 0;
    s_tail = 0;
    s_count = 0;
    s_rx_bytes = 0;
    s_dropped = 0;
    ring_unlock();
}

void ble_stream_set_streaming(bool active)
{
    atomic_store(&s_streaming, active);
}

bool ble_stream_is_streaming(void)
{
    return atomic_load(&s_streaming);
}

int64_t ble_stream_last_write_us(void)
{
    if (!s_lock) return 0;
    ring_lock();
    int64_t t = s_last_write_us;
    ring_unlock();
    return t;
}

static void note_dropped(size_t len)
{
    if (!s_lock) return;
    ring_lock();
    s_dropped += (uint32_t)len;
    ring_unlock();
}

uint32_t ble_stream_dropped(void)
{
    if (!s_lock) return 0;
    ring_lock();
    uint32_t n = s_dropped;
    ring_unlock();
    return n;
}

uint32_t ble_stream_rx_bytes(void)
{
    if (!s_lock) return 0;
    ring_lock();
    uint32_t n = s_rx_bytes;
    ring_unlock();
    return n;
}

static void notify_bytes(const uint8_t *data, size_t len)
{
    uint16_t conn = s_conn;
    if (conn == BLE_HS_CONN_HANDLE_NONE || s_ctrl_handle == 0) return;
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, (uint16_t)len);
    if (!om) return;
    int rc = ble_gatts_notify_custom(conn, s_ctrl_handle, om);
    if (rc != 0) {
        ESP_LOGD(TAG, "notify %02x fallo: %d", data[0], rc);
    }
}

void ble_stream_notify_started(uint32_t rate)
{
    uint8_t msg[5] = {
        BLE_EVT_STARTED,
        (uint8_t)(rate & 0xFF), (uint8_t)((rate >> 8) & 0xFF),
        (uint8_t)((rate >> 16) & 0xFF), (uint8_t)((rate >> 24) & 0xFF),
    };
    notify_bytes(msg, sizeof(msg));
}

void ble_stream_notify_stopped(void)
{
    uint8_t msg = BLE_EVT_STOPPED;
    notify_bytes(&msg, 1);
}

void ble_stream_send_key(uint8_t key)
{
    if (key != BLE_EVT_KEY_PLAY_PAUSE && key != BLE_EVT_KEY_NEXT &&
        key != BLE_EVT_KEY_PREV) {
        return;
    }
    notify_bytes(&key, 1);
}

/* ───────────────────────── GATT ───────────────────────── */

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    int which = (int)(intptr_t)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR && which == 1) {
        uint16_t len = 0;
        if (OS_MBUF_PKTLEN(ctxt->om) > 16) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if (ble_hs_mbuf_to_flat(ctxt->om, s_wr_buf, 16, &len) != 0) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        ble_ctrl_msg_t msg;
        if (ble_proto_parse_ctrl(s_wr_buf, len, &msg) != BLE_CTRL_PARSE_OK) {
            ESP_LOGW(TAG, "control invalido (%u bytes)", (unsigned)len);
            return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
        }
        if (msg.op == BLE_CTRL_START) {
            ESP_LOGI(TAG, "START del movil: IMA ADPCM %lu Hz",
                     (unsigned long)msg.rate);
            player_start_stream(msg.rate);
        } else if (msg.op == BLE_CTRL_STOP) {
            ESP_LOGI(TAG, "STOP del movil");
            player_stop_stream();
        }
        return 0;
    }

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR && which == 2) {
        uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
        if (len == 0) return 0;
        if (len > BLE_AUDIO_CHUNK + 2) {
            /* Fuera de contrato: se descarta el paquete entero. */
            note_dropped(len);
            return 0;
        }
        uint16_t copied = 0;
        if (ble_hs_mbuf_to_flat(ctxt->om, s_wr_buf, sizeof(s_wr_buf), &copied) != 0) {
            return 0;
        }
        ring_write(s_wr_buf, copied);
        return 0;
    }

    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = &s_ctrl_uuid.u,
                .access_cb = gatt_access,
                .arg = (void *)(intptr_t)1,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_ctrl_handle,
            },
            {
                .uuid = &s_audio_uuid.u,
                .access_cb = gatt_access,
                .arg = (void *)(intptr_t)2,
                .flags = BLE_GATT_CHR_F_WRITE_NO_RSP,
                .val_handle = &s_audio_handle,
            },
            {0},
        },
    },
    {0},
};

/* ───────────────────────── GAP / anuncio ───────────────────────── */

static int gap_event(struct ble_gap_event *event, void *arg);

static void advertise(void)
{
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) return;
    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;

    const char *name = ble_svc_gap_device_name();
    fields.name = (uint8_t *)name;
    fields.name_len = (uint8_t)strlen(name);
    fields.name_is_complete = 1;

    fields.uuids128 = &s_svc_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "adv fields: %d", rc);
        return;
    }
    struct ble_gap_adv_params params;
    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = 0x00A0; /* 100 ms */
    params.itvl_max = 0x00F0; /* 150 ms */
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &params, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "adv start: %d", rc);
    }
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            ESP_LOGW(TAG, "conexion fallida: %d", event->connect.status);
            advertise();
            return 0;
        }
        s_conn = event->connect.conn_handle;
        ESP_LOGI(TAG, "conectado (handle=%u)", (unsigned)s_conn);
        ble_hs_hci_util_set_data_len(s_conn, LL_PACKET_LEN, LL_PACKET_TIME);
#if CONFIG_BT_NIMBLE_50_FEATURE_SUPPORT
        ble_gap_set_prefered_le_phy(s_conn, BLE_HCI_LE_PHY_2M_PREF_MASK,
                                    BLE_HCI_LE_PHY_2M_PREF_MASK, 0);
#endif
        /* El central (movil) es quien pide el intervalo alto (7.5 ms) con
         * requestConnectionPriority(HIGH). No forzamos otro update desde el
         * periferico: con max_ce_len=0 el controlador saca un assert
         * (llc_con_upd.c). */
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGW(TAG, "desconectado: reason=%d", event->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        ble_stream_set_streaming(false);
        player_stop_stream();
        advertise();
        return 0;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "MTU=%u", (unsigned)event->mtu.value);
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_ctrl_handle) {
            ESP_LOGI(TAG, "movil suscrito a control: %d",
                     (int)event->subscribe.cur_notify);
        }
        return 0;

    case BLE_GAP_EVENT_CONN_UPDATE:
        if (event->conn_update.status == 0) {
            struct ble_gap_conn_desc d;
            if (ble_gap_conn_find(event->conn_update.conn_handle, &d) == 0) {
                ESP_LOGI(TAG, "parametros: itvl=%.2f ms latencia=%u timeout=%u",
                         d.conn_itvl * 1.25, (unsigned)d.conn_latency,
                         (unsigned)d.supervision_timeout);
            }
        }
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (s_conn == BLE_HS_CONN_HANDLE_NONE) advertise();
        return 0;

    default:
        return 0;
    }
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE reset: %d", reason);
}

static void on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) != 0) {
        ESP_LOGE(TAG, "sin direccion BLE");
        return;
    }
    uint8_t addr_type = 0;
    if (ble_hs_id_infer_auto(0, &addr_type) != 0) {
        ESP_LOGE(TAG, "no pude inferir tipo de direccion");
        return;
    }
    s_own_addr_type = addr_type;
    uint8_t addr[6] = {0};
    ble_hs_id_copy_addr(s_own_addr_type, addr, NULL);
    ESP_LOGI(TAG, "BLE listo: %02X:%02X:%02X:%02X:%02X:%02X",
             addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    advertise();
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_stream_init(void)
{
    s_ring = heap_caps_malloc(RING_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_ring) {
        /* Na de RAM interna: son 64 KB y quedan justos; mejor sin BLE. */
        ESP_LOGE(TAG, "sin PSRAM para el anillo BLE (sigo sin receptor BLE)");
        return ESP_ERR_NO_MEM;
    }
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

#if CONFIG_BT_NIMBLE_GAP_SERVICE
    ble_svc_gap_init();
#endif
    ble_svc_gatt_init();

    int rc = ble_gatts_count_cfg(s_svcs);
    if (rc == 0) rc = ble_gatts_add_svcs(s_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT: %d", rc);
        return ESP_FAIL;
    }
    ble_att_set_preferred_mtu(517);
    rc = ble_svc_gap_device_name_set(BLE_PROTO_NAME);
    if (rc != 0) {
        ESP_LOGW(TAG, "nombre GAP: %d", rc);
    }
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "receptor BLE iniciado como '%s'", BLE_PROTO_NAME);
    return ESP_OK;
}
