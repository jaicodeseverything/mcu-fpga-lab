// BLE GATT service: 6e400001-b5a3-f393-e0a9-e50e24dcca9e
// Advertises as "MCU-FPGA-Lab" on ESP32-S3 and Pico W.
// @ble_present ble_ok
// @ble_connected ble_conn
// @ble_rx ble_in
// @ble_tx ble_out
module ble_demo(input ble_ok, input ble_conn, input ble_in, output ble_out);
    assign ble_out = ble_in & ble_conn & ble_ok;
endmodule
