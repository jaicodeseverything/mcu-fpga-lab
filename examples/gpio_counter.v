// Example only. Verify GPIO4 is free on your board before using it.
// @clock clk 10
// @gpio led 4
module blink(input clk, output led);
    reg [3:0] count;
    always @(posedge clk) begin
        count <= count + 4'd1;
    end
    assign led = count[3];
endmodule
