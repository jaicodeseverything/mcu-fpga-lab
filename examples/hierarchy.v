// Top module comes first. Helpers may follow in any order.
module top(input [3:0] a, input [3:0] b, output [3:0] y);
    adder u_add(.a(a), .b(b), .sum(y));
endmodule

module adder(input [3:0] a, input [3:0] b, output [3:0] sum);
    assign sum = a + b;
endmodule
