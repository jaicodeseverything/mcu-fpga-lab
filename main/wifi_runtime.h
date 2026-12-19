#pragma once
#include <stdbool.h>

void lab_wifi_configure(const char *path);
void lab_wifi_stop(void);
void lab_wifi_poll(void);
bool lab_wifi_present(void);
bool lab_wifi_connected(void);
bool lab_wifi_rx(void);
void lab_wifi_tx(bool bit);
