module counter(
    input clk,
    output reg [3:0] q
);
    always @(posedge clk) begin
        q <= q + 4'd1;
    end
endmodule
