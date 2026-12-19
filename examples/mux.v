module mux(
    input [3:0] a,
    input [3:0] b,
    input sel,
    output [3:0] y,
    output equal
);
    assign y = sel ? a : b;
    assign equal = a == b;
endmodule
