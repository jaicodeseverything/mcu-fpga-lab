module case_mux(
    input [1:0] sel,
    input [3:0] a, b,
    output reg [3:0] y
);
    always @(*) begin
        y = 4'd0;
        case (sel)
            2'd0: y = a;
            2'd1: y = b;
            default: y = 4'd0;
        endcase
    end
endmodule
