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
    valid("module t(input clk, output reg q); always @(negedge clk) q<=1; endmodule");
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
    valid("module top(input a,b, output y,z); inv u(.a(a),.y(y)); inv v(.a(b),.y(z)); endmodule "
          "module inv(input a, output y); assign y=~a; endmodule");
    memset(in,0,sizeof(in)); in[0]=1;
    assert(!vs_eval(&c,in,out)); assert(out[2]==0 && out[3]==1);
    valid("module top(input clk, output [3:0] q); mid u(.clk(clk),.q(q)); endmodule "
          "module mid(input clk, output [3:0] q); ctr v(.clk(clk),.q(q)); endmodule "
          "module ctr(input clk, output reg [3:0] q); always @(posedge clk) q<=q+4'd1; endmodule");
    memset(state,0,sizeof(state)); in[0]=1;
    assert(!vs_step(&c,in,state,out)); assert(out[1]==1);
    assert(!vs_step(&c,in,state,out)); assert(out[1]==2);
    invalid("module top(input a, output y); missing u(.a(a),.y(y)); endmodule");
    invalid("module top(input a, output y); inv u(.a(a)); endmodule module inv(input a, output y); assign y=~a; endmodule");
    invalid("module top(input a, output y); top u(.a(a),.y(y)); endmodule");
    invalid("module top(input a, output y); inv u(.a(a),.y(y)); inv u(.a(a),.y(y)); endmodule module inv(input a, output y); assign y=~a; endmodule");
    const char *design_tb="module top(); endmodule module helper(); endmodule module tb; initial begin end endmodule";
    assert(!strncmp(design_tb+vs_design_end(design_tb),"module tb",9));
    valid("module ops(input [7:0] a,b, output [15:0] product, output [7:0] quotient,rem,shl,shr,cat, "
          "output logic_unused); assign product=a*b; assign quotient=a/b; assign rem=a%b; "
          "assign shl=a<<b; assign shr=a>>b; assign cat={a[3:0],b[3:0]}; assign logic_unused=(a&&b)||(!a); endmodule");
    memset(in,0,sizeof(in)); in[0]=13; in[1]=3;
    assert(!vs_eval(&c,in,out));
    assert(out[2]==39 && out[3]==4 && out[4]==1 && out[5]==104 && out[6]==1 && out[7]==0xd3 && out[8]==1);
    in[1]=0; assert(!vs_eval(&c,in,out)); assert(out[3]==0 && out[4]==0);
    valid("module t(input [3:0] a, output [7:0] n,p, output ra,ro,rx,rn,rb); "
          "assign n=-a; assign p=2**a; assign ra=&a; assign ro=|a; assign rx=^a; "
          "assign rn=~&a; assign rb=a^~4'b0011; endmodule");
    in[0]=3; assert(!vs_eval(&c,in,out)); assert(out[1]==253 && out[2]==8);
    assert(out[3]==0 && out[4]==1 && out[5]==0 && out[6]==1 && out[7]==1);
    valid("module top(input [3:0] a, output [3:0] y); inv u(.a(a),.y(y)); endmodule "
          "module inv(input [3:0] a, output [3:0] y); assign y={a[1:0],a[3:2]} ^ 4'hf; endmodule");
    in[0]=9; assert(!vs_eval(&c,in,out)); assert(out[1]==9);
    valid("module ram(input clk,we, input [2:0] addr, input [7:0] d, output [7:0] q); "
          "reg [7:0] mem [0:7]; always @(posedge clk) if(we) mem[addr]<=d; assign q=mem[addr]; endmodule");
    uint32_t previous[64]={0};
    memset(in,0,sizeof(in)); memset(state,0,sizeof(state));
    in[1]=1; in[2]=3; in[3]=0xa5;
    assert(!vs_event(&c,in,previous,state,out)); memcpy(previous,out,c.ns*sizeof(*out));
    in[0]=1; assert(!vs_event(&c,in,previous,state,out)); assert(out[4]==0xa5);
    memcpy(previous,out,c.ns*sizeof(*out));
    in[0]=0; in[2]=4; in[3]=0x5a;
    assert(!vs_event(&c,in,previous,state,out)); assert(out[4]==0);
    memcpy(previous,out,c.ns*sizeof(*out)); in[0]=1;
    assert(!vs_event(&c,in,previous,state,out)); assert(out[4]==0x5a);
    memcpy(previous,out,c.ns*sizeof(*out)); in[2]=3;
    assert(!vs_event(&c,in,previous,state,out)); assert(out[4]==0xa5);
    valid("module top(input clk,we, input [1:0] a, input [7:0] d, output [7:0] q); "
          "ram u(.clk(clk),.we(we),.a(a),.d(d),.q(q)); endmodule "
          "module ram(input clk,we, input [1:0] a, input [7:0] d, output [7:0] q); "
          "reg [7:0] mem [3:0]; always @(posedge clk) if(we) mem[a]<=d; assign q=mem[a]; endmodule");
    memset(in,0,sizeof(in)); memset(state,0,sizeof(state)); memset(previous,0,sizeof(previous));
    in[1]=1; in[2]=2; in[3]=42; in[0]=1;
    assert(!vs_event(&c,in,previous,state,out)); assert(out[4]==42);
    valid("module t(input a,b,rst, output reg x,y,z); "
          "always @(posedge a or negedge rst) if(!rst) x<=0; else x<=~x; "
          "always @(negedge b) y<=x; always @(posedge a) z<=y; endmodule");
    memset(in,0,sizeof(in)); memset(state,0,sizeof(state)); memset(previous,0,sizeof(previous));
    in[2]=1; assert(!vs_event(&c,in,previous,state,out)); memcpy(previous,out,c.ns*sizeof(*out));
    in[0]=1; in[1]=1;
    assert(!vs_event(&c,in,previous,state,out)); assert(out[3]==1 && out[5]==0);
    memcpy(previous,out,c.ns*sizeof(*out)); in[0]=0; in[1]=0;
    assert(!vs_event(&c,in,previous,state,out)); assert(out[4]==1);
    memcpy(previous,out,c.ns*sizeof(*out)); in[2]=0;
    assert(!vs_event(&c,in,previous,state,out)); assert(out[3]==0);
    valid("module t(input clk, output reg a,b); always @(posedge clk) a<=~a; "
          "always @(posedge a) b<=~b; endmodule");
    memset(in,0,sizeof(in)); memset(state,0,sizeof(state)); memset(previous,0,sizeof(previous));
    in[0]=1; assert(!vs_event(&c,in,previous,state,out)); assert(out[1]==1 && out[2]==1);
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
    valid("module g(input a, input b, input c, output ya, output yn, output yo, output ynr, output yx, output yxn, output yb, output ynt, output ya3);"
          " and u1(ya,a,b); nand u2(yn,a,b); or u3(yo,a,b); nor u4(ynr,a,b);"
          " xor u5(yx,a,b); xnor u6(yxn,a,b); buf u7(yb,a); not (ynt,a); and (ya3,a,b,c); endmodule");
    in[0]=1; in[1]=0; in[2]=1;
    assert(!vs_eval(&c,in,out));
    assert(out[3]==0 && out[4]==1 && out[5]==1 && out[6]==0 && out[7]==1 && out[8]==0 && out[9]==1 && out[10]==0 && out[11]==0);
    in[0]=1; in[1]=1; in[2]=1;
    assert(!vs_eval(&c,in,out));
    assert(out[3]==1 && out[4]==0 && out[5]==1 && out[6]==0 && out[7]==0 && out[8]==1 && out[9]==1 && out[10]==0 && out[11]==1);
    assert(vs_compile(&c,"module g(input a, output y); and u1(y,a); endmodule")!=0);
    puts("All simulator tests passed");
}
