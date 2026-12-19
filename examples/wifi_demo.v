// Create wifi.txt on the Lab drive with 3 lines:
//   SSID
//   password (blank for open network)
//   destination IPv4 address
// @wifi_present present
// @wifi_connected connected
// @wifi_rx received
// @wifi_tx send_bit
module wifi_demo(input present, input connected, input received, output send_bit);
    assign send_bit = received & connected & present;
endmodule
