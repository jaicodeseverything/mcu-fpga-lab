// Bluetooth Classic SPP (Pico W only): "MCU-FPGA-Lab SPP"
// On regular non-W Pico, inputs stay low and TX does nothing.
// @bt_present bt_ok
// @bt_connected bt_conn
// @bt_rx bt_in
// @bt_tx bt_out
module bt_classic_demo(input bt_ok, input bt_conn, input bt_in, output bt_out);
    assign bt_out = bt_in & bt_conn & bt_ok;
endmodule
