module ram(input clk, input we, input [1:0] addr,
           input [7:0] data, output [7:0] q);
    reg [7:0] mem [0:3];
    always @(posedge clk) if (we) mem[addr] <= data;
    assign q = mem[addr];
endmodule

module tb;
    reg clk, we;
    reg [1:0] addr;
    reg [7:0] data;
    wire [7:0] q;
    ram dut(.clk(clk), .we(we), .addr(addr), .data(data), .q(q));
    initial begin
        clk=0; we=1; addr=2; data=8'hA5;
        #5; clk=1;
        #5; if(q!=8'hA5) $error;
        clk=0; we=0; addr=1;
        #5; if(q!=0) $error;
        $finish;
    end
endmodule
