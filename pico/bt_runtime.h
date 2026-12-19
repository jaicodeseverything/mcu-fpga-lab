#pragma once
#include <stdbool.h>

void lab_bt_start(bool want_ble, bool want_classic);
void lab_bt_stop(void);
bool lab_ble_present(void);
bool lab_ble_connected(void);
bool lab_ble_rx(void);
void lab_ble_tx(bool bit);
bool lab_bt_present(void);
bool lab_bt_connected(void);
bool lab_bt_rx(void);
void lab_bt_tx(bool bit);
