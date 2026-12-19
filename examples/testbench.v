module adder(input [3:0] a, input [3:0] b, output [4:0] sum);
    assign sum = a + b;
endmodule

module tb;
    reg [3:0] a, b;
    wire [4:0] sum;
    adder dut(.a(a), .b(b), .sum(sum));
    initial begin
        a = 4'd0;
        b = 4'd0;
        #1;
        if (sum != 5'd0) $error("zero");
        a = 4'd15;
        b = 4'd1;
        #1;
        if (sum != 5'd16) $error("carry");
        $finish;
    end
endmodule
