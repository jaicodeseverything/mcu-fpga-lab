#pragma once
#include <stdbool.h>
void lab_wireless_init(void);
void lab_wireless_configure(void);
void lab_wireless_poll(void);
bool lab_wireless_present(void);
bool lab_wireless_connected(void);
bool lab_wireless_rx(void);
void lab_wireless_tx(bool bit);
