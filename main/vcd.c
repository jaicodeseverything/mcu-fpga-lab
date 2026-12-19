#include "vcd.h"
#include <string.h>

int vcd_open(vcd_writer *w,const char *path,const vs_circuit *c) {
    memset(w,0,sizeof(*w)); w->c=c; w->file=fopen(path,"w");
    if(!w->file) return -1;
    fprintf(w->file,"$timescale 1ns $end\n$scope module mcu_fpga_lab $end\n");
    for(int i=0;i<c->ns;i++)
        fprintf(w->file,"$var wire %d s%d %s $end\n",c->signals[i].width,i,c->signals[i].name);
    fprintf(w->file,"$upscope $end\n$enddefinitions $end\n");
    return ferror(w->file)?-1:0;
}
void vcd_sample(void *arg,uint64_t time,const uint32_t *values) {
    vcd_writer *w=arg;
    if(!w || !w->file || w->failed) return;
    if(ftell(w->file)>262144) {w->failed=1; return;}
    if(!w->started || time!=w->last) {
        fprintf(w->file,"#%llu\n",(unsigned long long)time);
        w->last=time; w->started=1;
    }
    for(int i=0;i<w->c->ns;i++) {
        int width=w->c->signals[i].width;
        if(width==1) fprintf(w->file,"%c%s%d\n",values[i]&1?'1':'0',"s",i);
        else {
            fputc('b',w->file);
            for(int b=width-1;b>=0;b--) fputc((values[i]>>b)&1?'1':'0',w->file);
            fprintf(w->file," s%d\n",i);
        }
    }
}
int vcd_close(vcd_writer *w) {
    if(!w->file) return -1;
    int err=ferror(w->file) || w->failed; int rc=fclose(w->file); w->file=NULL;
    return err || rc ? -1 : 0;
}
