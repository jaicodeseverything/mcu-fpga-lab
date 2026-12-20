idf_component_register(SRCS "main.c" "vsim.c" "io_runtime.c" "wifi_runtime.c" "ble_runtime.c" "bt_classic_esp32.c" "vcd.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES fatfs wear_levelling esp_partition nvs_flash esp_driver_gpio esp_driver_ledc esp_timer esp_wifi esp_netif esp_event lwip bt)
