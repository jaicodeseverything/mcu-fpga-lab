// Example only. Verify GPIO4 is free on your board before using it.
// @clock clk 10
// @gpio clock_out 4
module clock_demo(input clk, output clock_out);
    assign clock_out = clk;
endmodule
