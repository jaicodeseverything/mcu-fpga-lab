#include "bt_runtime.h"
#include "wireless.h"
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "btstack.h"
#include "lab_bt.h"
#include <stdio.h>
#include <string.h>

#define RFCOMM_SERVER_CHANNEL 1

static bool s_started = false;
static bool s_want_ble = false;
static bool s_want_classic = false;
static bool s_ble_connected = false;
static bool s_ble_rx_bit = false;
static bool s_ble_tx_bit = false;
static bool s_ble_notify = false;
static hci_con_handle_t s_ble_handle = HCI_CON_HANDLE_INVALID;

static bool s_bt_connected = false;
static bool s_bt_rx_bit = false;
static uint16_t s_rfcomm_cid = 0;
static uint8_t s_spp_service_buffer[150];
static btstack_packet_callback_registration_t s_hci_cb;

static const uint8_t s_adv_data[] = {
    0x02, BLUETOOTH_DATA_TYPE_FLAGS, 0x06,
    0x0d, BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME,
    'M','C','U','-','F','P','G','A','-','L','a','b'
};

static uint16_t att_read_callback(hci_con_handle_t handle, uint16_t att_handle,
                                  uint16_t offset, uint8_t *buffer, uint16_t buffer_size) {
    (void)handle;
    if (att_handle == ATT_CHARACTERISTIC_6e400003_b5a3_f393_e0a9_e50e24dcca9e_01_VALUE_HANDLE) {
        uint8_t val = s_ble_tx_bit ? 1 : 0;
        return att_read_callback_handle_blob(&val, 1, offset, buffer, buffer_size);
    }
    return 0;
}

static int att_write_callback(hci_con_handle_t handle, uint16_t att_handle,
                              uint16_t transaction_mode, uint16_t offset,
                              uint8_t *buffer, uint16_t buffer_size) {
    (void)handle;
    (void)transaction_mode;
    (void)offset;
    if (att_handle == ATT_CHARACTERISTIC_6e400002_b5a3_f393_e0a9_e50e24dcca9e_01_VALUE_HANDLE) {
        if (buffer_size >= 1) s_ble_rx_bit = (buffer[0] & 1) != 0;
        return 0;
    }
    if (att_handle == ATT_CHARACTERISTIC_6e400003_b5a3_f393_e0a9_e50e24dcca9e_01_CLIENT_CONFIGURATION_HANDLE) {
        if (buffer_size >= 2) s_ble_notify = little_endian_read_16(buffer, 0) == GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION;
        return 0;
    }
    return 0;
}

static void packet_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    if (packet_type == RFCOMM_DATA_PACKET) {
        if (size >= 1) s_bt_rx_bit = (packet[0] & 1) != 0;
        return;
    }
    if (packet_type != HCI_EVENT_PACKET) return;
    switch (hci_event_packet_get_type(packet)) {
    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
            if (s_want_ble) {
                uint16_t adv_int_min = 0x0030;
                uint16_t adv_int_max = 0x0030;
                bd_addr_t null_addr = {0};
                gap_advertisements_set_params(adv_int_min, adv_int_max, 0, 0, null_addr, 0x07, 0x00);
                gap_advertisements_set_data(sizeof(s_adv_data), (uint8_t *)s_adv_data);
                gap_advertisements_enable(1);
            }
            if (s_want_classic) {
                gap_set_local_name("MCU-FPGA-Lab");
                gap_discoverable_control(1);
            }
        }
        break;
    case HCI_EVENT_LE_META:
        if (hci_event_le_meta_get_subevent_code(packet) == HCI_SUBEVENT_LE_CONNECTION_COMPLETE) {
            s_ble_handle = hci_subevent_le_connection_complete_get_connection_handle(packet);
            s_ble_connected = true;
        }
        break;
    case HCI_EVENT_DISCONNECTION_COMPLETE:
        if (hci_event_disconnection_complete_get_connection_handle(packet) == s_ble_handle) {
            s_ble_handle = HCI_CON_HANDLE_INVALID;
            s_ble_connected = false;
            s_ble_notify = false;
            if (s_want_ble) gap_advertisements_enable(1);
        }
        break;
    case RFCOMM_EVENT_INCOMING_CONNECTION: {
        uint8_t ch = rfcomm_event_incoming_connection_get_server_channel(packet);
        uint16_t cid = rfcomm_event_incoming_connection_get_rfcomm_cid(packet);
        if (ch == RFCOMM_SERVER_CHANNEL && !s_bt_connected) {
            s_rfcomm_cid = cid;
            rfcomm_accept_connection(cid);
        } else {
            rfcomm_decline_connection(cid);
        }
        break;
    }
    case RFCOMM_EVENT_CHANNEL_OPENED:
        if (rfcomm_event_channel_opened_get_status(packet) == ERROR_CODE_SUCCESS) {
            s_rfcomm_cid = rfcomm_event_channel_opened_get_rfcomm_cid(packet);
            s_bt_connected = true;
        } else {
            s_rfcomm_cid = 0;
            s_bt_connected = false;
        }
        break;
    case RFCOMM_EVENT_CHANNEL_CLOSED:
        if (rfcomm_event_channel_closed_get_rfcomm_cid(packet) == s_rfcomm_cid) {
            s_rfcomm_cid = 0;
            s_bt_connected = false;
        }
        break;
    default:
        break;
    }
}

void lab_bt_start(bool want_ble, bool want_classic) {
    if (!lab_wireless_present()) return;
    s_want_ble = s_want_ble || want_ble;
    s_want_classic = s_want_classic || want_classic;
    if (!s_want_ble && !s_want_classic) return;
    if (s_started) {
        if (s_want_ble && !s_ble_connected) gap_advertisements_enable(1);
        if (s_want_classic) gap_discoverable_control(1);
        return;
    }
    s_started = true;
    l2cap_init();
    sm_init();
    att_server_init(profile_data, att_read_callback, att_write_callback);
    rfcomm_init();
    rfcomm_register_service(packet_handler, RFCOMM_SERVER_CHANNEL, 0xffff);
    sdp_init();
    memset(s_spp_service_buffer, 0, sizeof(s_spp_service_buffer));
    spp_create_sdp_record(s_spp_service_buffer, sdp_create_service_record_handle(),
                          RFCOMM_SERVER_CHANNEL, "MCU-FPGA-Lab SPP");
    sdp_register_service(s_spp_service_buffer);
    s_hci_cb.callback = &packet_handler;
    hci_add_event_handler(&s_hci_cb);
    att_server_register_packet_handler(packet_handler);
    hci_power_control(HCI_POWER_ON);
}

void lab_bt_stop(void) {
    s_ble_rx_bit = false;
    s_bt_rx_bit = false;
    if (!s_started) return;
    gap_advertisements_enable(0);
    gap_discoverable_control(0);
}

bool lab_ble_present(void) { return lab_wireless_present(); }
bool lab_ble_connected(void) { return s_ble_connected; }
bool lab_ble_rx(void) { return s_ble_rx_bit; }
void lab_ble_tx(bool bit) {
    s_ble_tx_bit = bit;
    if (!s_ble_connected || !s_ble_notify || s_ble_handle == HCI_CON_HANDLE_INVALID) return;
    uint8_t b = bit ? 1 : 0;
    att_server_notify(s_ble_handle,
        ATT_CHARACTERISTIC_6e400003_b5a3_f393_e0a9_e50e24dcca9e_01_VALUE_HANDLE, &b, 1);
}

bool lab_bt_present(void) { return lab_wireless_present(); }
bool lab_bt_connected(void) { return s_bt_connected; }
bool lab_bt_rx(void) { return s_bt_rx_bit; }
void lab_bt_tx(bool bit) {
    if (!s_bt_connected || !s_rfcomm_cid) return;
    uint8_t b = bit ? 1 : 0;
    rfcomm_send(s_rfcomm_cid, &b, 1);
}
