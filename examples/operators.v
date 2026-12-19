module operations(input [7:0] a, input [7:0] b,
                  output [15:0] product, output [7:0] quotient,
                  output [7:0] shifted, output [7:0] packed_bits,
                  output valid);
    assign product = a * b;
    assign quotient = b ? a / b : 0;
    assign shifted = a << 2;
    assign packed_bits = {a[3:0], b[3:0]};
    assign valid = (|a) && (b != 0);
endmodule
