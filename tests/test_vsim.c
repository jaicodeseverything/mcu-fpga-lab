#include "../main/vsim.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static vs_circuit c;
static void valid(const char *s) {
    if(vs_compile(&c,s)) { fprintf(stderr,"%s\n",c.error); assert(0); }
}
static void invalid(const char *s) { assert(vs_compile(&c,s)!=0); }
int main(void) {
    valid("module test(input a, input b, output y); assign y=a & b; endmodule");
    for(int a=0;a<2;a++) for(int b=0;b<2;b++) {
        uint32_t in[64]={a,b}, out[64];
        assert(!vs_eval(&c,in,out)); assert(out[2]==(uint32_t)(a&b));
    }
    valid("// hi\nmodule t(a,b,y); input a,b; output y; wire w; assign y=~w; assign w=a ^ b; endmodule");
    uint32_t in[64]={1,0}, out[64];
    assert(!vs_eval(&c,in,out)); assert(out[2]==0);
    valid("module t(input a, output y); assign y=(a | 1'b0) ^ 1'b1; endmodule");
    assert(!vs_eval(&c,in,out)); assert(out[1]==0);
    invalid("module t(input a, output y); assign y=missing; endmodule");
    invalid("module t(output y); assign y=~y; endmodule");
    invalid("module t(output y); assign y=0; assign y=1; endmodule");
    invalid("module t(output y); endmodule");
    invalid("module t(input a, output y); always y=a; endmodule");
    invalid("module t(); /* unterminated");
    invalid("module t(); endmodule module s(); endmodule");
    valid("module adder(input [7:0] a, input [7:0] b, output [8:0] sum); assign sum=a+b; endmodule");
    in[0]=255; in[1]=1;
    assert(!vs_eval(&c,in,out)); assert(out[2]==256);
    valid("module m(input [3:0] a,b, input sel, output [3:0] y, output eq); assign y=sel ? a : b; assign eq=a==b; endmodule");
    in[0]=7; in[1]=3; in[2]=1;
    assert(!vs_eval(&c,in,out)); assert(out[3]==7 && out[4]==0);
    in[2]=0; assert(!vs_eval(&c,in,out)); assert(out[3]==3);
    valid("module t(input [7:0] a, output [3:0] y, output lt); assign y=a[7:4]; assign lt=a<8'h80; endmodule");
    in[0]=0xAB; assert(!vs_eval(&c,in,out)); assert(out[1]==10 && out[2]==0);
    valid("module t(input [3:0] a, output [4:0] y); assign y=a-4'd1; endmodule");
    in[0]=0; assert(!vs_eval(&c,in,out)); assert(out[1]==31);
    valid("module t(input [31:0] a, output [31:0] y); assign y=~a; endmodule");
    in[0]=0; assert(!vs_eval(&c,in,out)); assert(out[1]==UINT32_MAX);
    invalid("module t(input [32:0] a, output y); assign y=a; endmodule");
    invalid("module t(input [3:0] a, output y); assign y=a[4]; endmodule");
    valid("module ctr(input clk, output reg [3:0] q); always @(posedge clk) begin q <= q + 4'd1; end endmodule");
    uint32_t state[64]={0};
    in[0]=1;
    for(unsigned i=1;i<=20;i++) { assert(!vs_step(&c,in,state,out)); assert(out[1]==(i&15)); }
    valid("module swap(clk,a,b); input clk; output a,b; reg a,b; always @(posedge clk) begin a<=b; b<=a; end endmodule");
    memset(state,0,sizeof(state)); state[1]=1;
    assert(!vs_step(&c,in,state,out)); assert(out[1]==0 && out[2]==1);
    invalid("module t(input clk, output reg q); always @(negedge clk) q<=1; endmodule");
    invalid("module t(input clk, output reg q); always @(posedge clk) if (clk) q=1; endmodule");
    invalid("module t(input clk, output q); always @(posedge clk) q<=1; endmodule");
    valid("module t(input clk, input rst, input en, output reg [3:0] q); always @(posedge clk) begin if(rst) q<=0; else if(en) q<=q+4'd1; end endmodule");
    memset(state,0,sizeof(state)); memset(in,0,sizeof(in));
    in[0]=1; in[2]=1;
    assert(!vs_step(&c,in,state,out)); assert(out[3]==1);
    in[2]=0; assert(!vs_step(&c,in,state,out)); assert(out[3]==1);
    in[1]=1; assert(!vs_step(&c,in,state,out)); assert(out[3]==0);
    valid("module t(input clk, input [1:0] sel, output reg [3:0] q); always @(posedge clk) case(sel) 0: q<=4'd3; 1,2: q<=4'd7; default: q<=4'd9; endcase endmodule");
    memset(state,0,sizeof(state)); in[0]=1;
    for(unsigned i=0;i<4;i++) {in[1]=i; assert(!vs_step(&c,in,state,out)); assert(out[2]==(i==0?3:i==3?9:7));}
    valid("module t(input clk, input en, output reg a, output reg b); always @(posedge clk) begin a<=1; if(en) a<=0; b<=a; end endmodule");
    memset(state,0,sizeof(state)); in[0]=1; in[1]=0;
    assert(!vs_step(&c,in,state,out)); assert(out[2]==1 && out[3]==0);
    in[1]=1; assert(!vs_step(&c,in,state,out)); assert(out[2]==0 && out[3]==1);
    invalid("module t(input clk, output reg q); always @(posedge clk) q<=1; always @(posedge clk) q<=0; endmodule");
    invalid("module t(input clk, output reg q); always @(posedge clk) case(clk) default:q<=0; 1:q<=1; endcase endmodule");
    valid("module m(input [1:0] sel, input [3:0] a,b, output reg [3:0] y); always @(*) begin y=4'd0; case(sel) 0:y=a; 1:y=b; default:y=4'd5; endcase end endmodule");
    memset(in,0,sizeof(in)); in[1]=10; in[2]=6;
    for(unsigned i=0;i<4;i++) {in[0]=i; assert(!vs_eval(&c,in,out)); assert(out[3]==(i==0?10:i==1?6:5));}
    valid("module m(input [3:0] a, output reg [3:0] y); reg [1:0] t; always @* begin t=a+4'd1; y=t; end endmodule");
    in[0]=7; assert(!vs_eval(&c,in,out)); assert(out[1]==0);
    invalid("module m(input a, output reg y); always @* if(a) y=1; endmodule");
    invalid("module m(input a, output reg y); always @* y<=a; endmodule");
    const char *tb="module tb; reg [3:0] a,b; wire [4:0] sum; adder dut(.a(a),.b(b),.sum(sum)); initial begin a=15; b=1; #1; if(sum!=16) $error(\"bad\"); a=1; #2; if(sum!=2) $error(\"bad\"); $finish; end endmodule";
    valid("module adder(input [3:0] a, input [3:0] b, output [4:0] sum); assign sum=a+b; endmodule");
    vs_tb_result report;
    assert(!vs_testbench(&c,tb,"adder",&report,NULL,NULL));
    assert(report.checks==2 && report.failures==0 && report.time==3);
    const char *bad="module tb; adder dut(.a(a),.b(b),.sum(sum)); initial begin a=0; b=0; #1; if(sum!=1) $error(\"bad\"); end endmodule";
    assert(!vs_testbench(&c,bad,"adder",&report,NULL,NULL)); assert(report.failures==1);
    char name[VS_NAME];
    assert(vs_module_end("/* endmodule */ module x(); endmodule module tb;",name)>0);
    assert(!strcmp(name,"x") && vs_has_code(" // hi\n module tb;") && !vs_has_code(" // hi\n"));
    puts("All simulator tests passed");
}
