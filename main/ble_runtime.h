#pragma once
#include <stdbool.h>

void lab_ble_start(void);
void lab_ble_stop(void);
bool lab_ble_present(void);
bool lab_ble_connected(void);
bool lab_ble_rx(void);
void lab_ble_tx(bool bit);

void lab_bt_start(void);
void lab_bt_stop(void);
bool lab_bt_present(void);
bool lab_bt_connected(void);
bool lab_bt_rx(void);
void lab_bt_tx(bool bit);
