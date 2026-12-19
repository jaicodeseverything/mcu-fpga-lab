idf_component_register(SRCS "main.c" "vsim.c" "io_runtime.c" "vcd.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES fatfs wear_levelling esp_partition nvs_flash esp_driver_gpio esp_driver_ledc esp_timer)
