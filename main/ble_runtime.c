#include "ble_runtime.h"
#include "sdkconfig.h"
#if CONFIG_BT_NIMBLE_ENABLED
#include <string.h>
#include "esp_log.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "fpga_ble";
static const char *DEVICE_NAME = "MCU-FPGA-Lab";

// Custom 128-bit UUIDs (little-endian byte order)
// Service:  6e400001-b5a3-f393-e0a9-e50e24dcca9e (Nordic UART-style)
// RX write: 6e400002-b5a3-f393-e0a9-e50e24dcca9e
// TX notify:6e400003-b5a3-f393-e0a9-e50e24dcca9e
static const ble_uuid128_t s_svc_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t s_rx_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t s_tx_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

static bool s_started = false;
static bool s_present = false;
static bool s_active = false;
static volatile bool s_connected = false;
static volatile bool s_rx_bit = false;
static volatile bool s_tx_bit = false;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_tx_handle = 0;
static uint8_t s_own_addr_type = 0;

static void start_advertising(void);

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    if (ble_uuid_cmp(ctxt->chr->uuid, &s_rx_uuid.u) == 0 &&
        ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint8_t b = 0;
        uint16_t len = 0;
        if (ble_hs_mbuf_to_flat(ctxt->om, &b, 1, &len) == 0 && len >= 1) {
            s_rx_bit = (b & 1) != 0;
        }
        return 0;
    }
    if (ble_uuid_cmp(ctxt->chr->uuid, &s_tx_uuid.u) == 0 &&
        ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        uint8_t b = s_tx_bit ? 1 : 0;
        return os_mbuf_append(ctxt->om, &b, 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_rx_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &s_tx_uuid.u,
                .access_cb = gatt_access,
                .val_handle = &s_tx_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 }
        },
    },
    { 0 }
};

static int gap_event(struct ble_gap_event *event, void *arg) {
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_connected = true;
            ESP_LOGI(TAG, "BLE client connected");
        } else {
            s_connected = false;
            if (s_active) start_advertising();
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        s_connected = false;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        ESP_LOGI(TAG, "BLE client disconnected");
        if (s_active) start_advertising();
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (s_active) start_advertising();
        return 0;
    default:
        return 0;
    }
}

static void start_advertising(void) {
    if (!s_active) return;
    struct ble_gap_adv_params adv_params = {0};
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (const uint8_t *)DEVICE_NAME;
    fields.name_len = (uint8_t)strlen(DEVICE_NAME);
    fields.name_is_complete = 1;
    if (ble_gap_adv_set_fields(&fields) != 0) return;

    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    if (ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                          &adv_params, gap_event, NULL) == 0) {
        ESP_LOGI(TAG, "BLE advertising as %s", DEVICE_NAME);
    }
}

static void on_sync(void) {
    if (ble_hs_util_ensure_addr(0) != 0) return;
    if (ble_hs_id_infer_auto(0, &s_own_addr_type) != 0) return;
    s_present = true;
    start_advertising();
}

static void host_task(void *param) {
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void lab_ble_start(void) {
    s_active = true;
    if (s_started) {
        if (s_present && !s_connected) start_advertising();
        return;
    }
    s_started = true;
    esp_err_t rc = nimble_port_init();
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "nimble_port_init failed: %s", esp_err_to_name(rc));
        s_present = false;
        s_active = false;
        return;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(DEVICE_NAME);
    if (ble_gatts_count_cfg(s_gatt_svcs) != 0 ||
        ble_gatts_add_svcs(s_gatt_svcs) != 0) {
        ESP_LOGW(TAG, "BLE GATT registration failed");
        s_active = false;
        return;
    }
    nimble_port_freertos_init(host_task);
}

void lab_ble_stop(void) {
    s_active = false;
    s_rx_bit = false;
    if (s_present && !s_connected) {
        ble_gap_adv_stop();
    }
}

bool lab_ble_present(void) { return s_present; }
bool lab_ble_connected(void) { return s_connected; }
bool lab_ble_rx(void) { return s_rx_bit; }

void lab_ble_tx(bool bit) {
    s_tx_bit = bit;
    if (!s_connected || s_conn_handle == BLE_HS_CONN_HANDLE_NONE || !s_tx_handle) return;
    uint8_t b = bit ? 1 : 0;
    struct os_mbuf *om = ble_hs_mbuf_from_flat(&b, 1);
    if (om) {
        ble_gatts_notify_custom(s_conn_handle, s_tx_handle, om);
    }
}

void lab_bt_start(void) {}
void lab_bt_stop(void) {}
bool lab_bt_present(void) { return false; }
bool lab_bt_connected(void) { return false; }
bool lab_bt_rx(void) { return false; }
void lab_bt_tx(bool bit) { (void)bit; }
#endif
