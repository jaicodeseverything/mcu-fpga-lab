module edges(input clk_a, input clk_b, input rst_n,
             output reg a, output reg b);
    always @(posedge clk_a or negedge rst_n) begin
        if (!rst_n) a <= 0;
        else a <= ~a;
    end
    always @(negedge clk_b) b <= a;
endmodule
