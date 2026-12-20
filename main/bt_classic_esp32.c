#include "ble_runtime.h"
#include "sdkconfig.h"
#if CONFIG_IDF_TARGET_ESP32 && CONFIG_BT_BLUEDROID_ENABLED
#include <string.h>
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"
#include "esp_gap_bt_api.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_gatt_common_api.h"
#include "esp_spp_api.h"
#include "esp_log.h"

static const char *TAG = "fpga_bt";
static const char *DEVICE_NAME = "MCU-FPGA-Lab";

// Custom 128-bit UUIDs matching ESP32-S3 and Pico W (little-endian)
static uint8_t s_svc_uuid[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e
};
static uint8_t s_rx_uuid[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e
};
static uint8_t s_tx_uuid[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e
};

static bool s_started = false;
static bool s_present = false;
static bool s_want_ble = false;
static bool s_want_bt = false;

static volatile bool s_ble_connected = false;
static volatile bool s_ble_rx = false;
static volatile bool s_ble_tx = false;
static esp_gatt_if_t s_gatts_if = ESP_GATT_IF_NONE;
static uint16_t s_conn_id = 0;
static uint16_t s_svc_handle = 0;
static uint16_t s_tx_handle = 0;
static uint16_t s_rx_handle = 0;

static volatile bool s_bt_connected = false;
static volatile bool s_bt_rx = false;
static uint32_t s_spp_handle = 0;

static esp_ble_adv_data_t s_adv_data = {
    .set_scan_rsp = false,
    .include_name = true,
    .include_txpower = false,
    .min_interval = 0x20,
    .max_interval = 0x40,
    .flag = (ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT),
};

static esp_ble_adv_params_t s_adv_params = {
    .adv_int_min = 0x40,
    .adv_int_max = 0x80,
    .adv_type = ADV_TYPE_IND,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
    .channel_map = ADV_CHNL_ALL,
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
};

static void gap_ble_cb(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
    (void)param;
    if (event == ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT && s_want_ble) {
        esp_ble_gap_start_advertising(&s_adv_params);
    }
}

static void gatts_cb(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if,
                     esp_ble_gatts_cb_param_t *param) {
    switch (event) {
    case ESP_GATTS_REG_EVT: {
        s_gatts_if = gatts_if;
        esp_ble_gap_set_device_name(DEVICE_NAME);
        esp_ble_gap_config_adv_data(&s_adv_data);
        esp_gatt_srvc_id_t svc = {0};
        svc.is_primary = true;
        svc.id.uuid.len = ESP_UUID_LEN_128;
        memcpy(svc.id.uuid.uuid.uuid128, s_svc_uuid, 16);
        esp_ble_gatts_create_service(gatts_if, &svc, 8);
        break;
    }
    case ESP_GATTS_CREATE_EVT: {
        s_svc_handle = param->create.service_handle;
        esp_ble_gatts_start_service(s_svc_handle);
        esp_bt_uuid_t rx_u = { .len = ESP_UUID_LEN_128 };
        memcpy(rx_u.uuid.uuid128, s_rx_uuid, 16);
        esp_ble_gatts_add_char(s_svc_handle, &rx_u, ESP_GATT_PERM_WRITE,
                               ESP_GATT_CHAR_PROP_BIT_WRITE | ESP_GATT_CHAR_PROP_BIT_WRITE_NR,
                               NULL, NULL);
        esp_bt_uuid_t tx_u = { .len = ESP_UUID_LEN_128 };
        memcpy(tx_u.uuid.uuid128, s_tx_uuid, 16);
        esp_ble_gatts_add_char(s_svc_handle, &tx_u, ESP_GATT_PERM_READ,
                               ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_NOTIFY,
                               NULL, NULL);
        break;
    }
    case ESP_GATTS_ADD_CHAR_EVT:
        if (!memcmp(param->add_char.char_uuid.uuid.uuid128, s_rx_uuid, 16)) {
            s_rx_handle = param->add_char.attr_handle;
        } else if (!memcmp(param->add_char.char_uuid.uuid.uuid128, s_tx_uuid, 16)) {
            s_tx_handle = param->add_char.attr_handle;
        }
        break;
    case ESP_GATTS_CONNECT_EVT:
        s_conn_id = param->connect.conn_id;
        s_ble_connected = true;
        ESP_LOGI(TAG, "BLE client connected");
        break;
    case ESP_GATTS_DISCONNECT_EVT:
        s_ble_connected = false;
        ESP_LOGI(TAG, "BLE client disconnected");
        if (s_want_ble) esp_ble_gap_start_advertising(&s_adv_params);
        break;
    case ESP_GATTS_WRITE_EVT:
        if (param->write.handle == s_rx_handle && param->write.len >= 1) {
            s_ble_rx = (param->write.value[0] & 1) != 0;
        }
        if (param->write.need_rsp) {
            esp_ble_gatts_send_response(gatts_if, param->write.conn_id,
                                        param->write.trans_id, ESP_GATT_OK, NULL);
        }
        break;
    case ESP_GATTS_READ_EVT: {
        esp_gatt_rsp_t rsp = {0};
        rsp.attr_value.handle = param->read.handle;
        rsp.attr_value.len = 1;
        rsp.attr_value.value[0] = s_ble_tx ? 1 : 0;
        esp_ble_gatts_send_response(gatts_if, param->read.conn_id,
                                    param->read.trans_id, ESP_GATT_OK, &rsp);
        break;
    }
    default:
        break;
    }
}

static void spp_cb(esp_spp_cb_event_t event, esp_spp_cb_param_t *param) {
    switch (event) {
    case ESP_SPP_INIT_EVT:
        if (param->init.status == ESP_SPP_SUCCESS) {
            esp_bt_gap_set_device_name(DEVICE_NAME);
            esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
            esp_spp_start_srv(ESP_SPP_SEC_NONE, ESP_SPP_ROLE_SLAVE, 0, "MCU-FPGA-Lab SPP");
            ESP_LOGI(TAG, "Classic BT SPP listening as MCU-FPGA-Lab SPP");
        }
        break;
    case ESP_SPP_SRV_OPEN_EVT:
        s_spp_handle = param->srv_open.handle;
        s_bt_connected = true;
        ESP_LOGI(TAG, "Classic BT SPP client connected");
        break;
    case ESP_SPP_CLOSE_EVT:
        s_spp_handle = 0;
        s_bt_connected = false;
        ESP_LOGI(TAG, "Classic BT SPP client disconnected");
        break;
    case ESP_SPP_DATA_IND_EVT:
        if (param->data_ind.len >= 1) {
            s_bt_rx = (param->data_ind.data[0] & 1) != 0;
        }
        break;
    default:
        break;
    }
}

static void ensure_bt_init(void) {
    if (s_started) return;
    s_started = true;
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_err_t rc = esp_bt_controller_init(&bt_cfg);
    if (rc == ESP_OK) rc = esp_bt_controller_enable(ESP_BT_MODE_BTDM);
    if (rc == ESP_OK) rc = esp_bluedroid_init();
    if (rc == ESP_OK) rc = esp_bluedroid_enable();
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "Dual-mode BT init failed: %s", esp_err_to_name(rc));
        s_present = false;
        return;
    }
    s_present = true;
    esp_ble_gap_register_callback(gap_ble_cb);
    esp_ble_gatts_register_callback(gatts_cb);
    esp_ble_gatts_app_register(0);
    esp_spp_register_callback(spp_cb);
    esp_spp_cfg_t spp_cfg = {
        .mode = ESP_SPP_MODE_CB,
        .enable_l2cap_ertm = true,
        .tx_buffer_size = 0,
    };
    esp_spp_enhanced_init(&spp_cfg);
    ESP_LOGI(TAG, "Original ESP32 dual-mode BLE + Classic BT SPP ready");
}

void lab_ble_start(void) {
    s_want_ble = true;
    ensure_bt_init();
    if (s_present && !s_ble_connected) esp_ble_gap_start_advertising(&s_adv_params);
}

void lab_ble_stop(void) {
    s_want_ble = false;
    s_ble_rx = false;
    if (s_present && !s_ble_connected) esp_ble_gap_stop_advertising();
}

bool lab_ble_present(void) { return s_present; }
bool lab_ble_connected(void) { return s_ble_connected; }
bool lab_ble_rx(void) { return s_ble_rx; }

void lab_ble_tx(bool bit) {
    s_ble_tx = bit;
    if (!s_ble_connected || s_gatts_if == ESP_GATT_IF_NONE || !s_tx_handle) return;
    uint8_t b = bit ? 1 : 0;
    esp_ble_gatts_send_indicate(s_gatts_if, s_conn_id, s_tx_handle, 1, &b, false);
}

void lab_bt_start(void) {
    s_want_bt = true;
    ensure_bt_init();
    if (s_present) esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
}

void lab_bt_stop(void) {
    s_want_bt = false;
    s_bt_rx = false;
    if (s_present) esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE);
}

bool lab_bt_present(void) { return s_present; }
bool lab_bt_connected(void) { return s_bt_connected; }
bool lab_bt_rx(void) { return s_bt_rx; }

void lab_bt_tx(bool bit) {
    if (!s_bt_connected || !s_spp_handle) return;
    uint8_t b = bit ? 1 : 0;
    esp_spp_write(s_spp_handle, 1, &b);
}

#endif
