#include "../main/vcd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    vs_circuit c;
    assert(!vs_compile(&c,"module t(input a, output [3:0] y); assign y=a ? 4'd9 : 4'd0; endmodule"));
    vcd_writer w;
    assert(!vcd_open(&w,"test-wave.tmp",&c));
    uint32_t v[VS_MAX_SIGNALS]={0,0};
    vcd_sample(&w,0,v); v[0]=1;v[1]=9;vcd_sample(&w,5,v);
    assert(!vcd_close(&w));
    FILE *f=fopen("test-wave.tmp","r"); assert(f);
    char buf[2048]={0}; fread(buf,1,sizeof(buf)-1,f); fclose(f); remove("test-wave.tmp");
    assert(strstr(buf,"$timescale 1ns $end") && strstr(buf,"#5") && strstr(buf,"b1001 s1"));
    puts("VCD test passed");
}
