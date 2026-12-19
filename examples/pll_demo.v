// @pll clk 4 2
// @pll_lock locked
// @gpio led 4
module pll_demo(input clk, input locked, output led);
    reg [3:0] count;
    always @(posedge clk) begin
        if (locked) count <= count + 4'd1;
        else count <= 4'd0;
    end
    assign led = count[3];
endmodule
