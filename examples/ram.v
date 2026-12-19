module ram(input clk, input we, input [2:0] addr,
           input [7:0] data, output [7:0] q);
    reg [7:0] mem [0:7];
    always @(posedge clk) begin
        if (we) mem[addr] <= data;
    end
    assign q = mem[addr];
endmodule
