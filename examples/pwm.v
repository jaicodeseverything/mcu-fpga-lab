// Example only. Verify GPIO4 is free on your board before using it.
// @pwm duty 4 1000
module pwm_demo(output [7:0] duty);
    assign duty = 8'd128;
endmodule
