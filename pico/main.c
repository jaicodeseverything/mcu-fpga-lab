#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "tusb.h"
#include "ff.h"
#include "storage.h"
#include "io.h"
#include "wireless.h"
#include "vsim.h"
#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#define SOURCE_LIMIT 16384
static vs_circuit circuit;
static char source[SOURCE_LIMIT+1];
static char report[256];
static FATFS fs;
static bool ejected,dirty,run_pending,disk_ready;
static uint64_t commit_after;
static unsigned wave_bytes;
static bool wave_failed;
static bool selftest_ok;
static FIL wave;
static const char initial[]="module test(input a, input b, output y);\n  assign y = a & b;\nendmodule\n";
static void wave_write(const char *s,unsigned n) {
    UINT wrote=0;
    if(wave_failed || wave_bytes+n>16384 || f_write(&wave,s,n,&wrote)!=FR_OK || wrote!=n) {
        wave_failed=true; return;
    }
    wave_bytes+=n;
}
static void trace_wave(void *arg,uint64_t time,const uint32_t *values) {
    (void)arg; char line[96];
    int n=snprintf(line,sizeof(line),"#%llu\n",(unsigned long long)time); wave_write(line,n);
    for(int i=0;i<circuit.ns;i++) {
        if(circuit.signals[i].width==1) {
            n=snprintf(line,sizeof(line),"%cs%d\n",values[i]&1?'1':'0',i);
        } else {
            int pos=0; line[pos++]='b';
            for(int b=circuit.signals[i].width-1;b>=0;b--) line[pos++]=((values[i]>>b)&1)?'1':'0';
            n=snprintf(line+pos,sizeof(line)-pos," s%d\n",i)+pos;
        }
        wave_write(line,n);
    }
}
static bool wave_open(void) {
    wave_bytes=0; wave_failed=false;
    if(f_open(&wave,"wave.tmp",FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK) return false;
    const char *head="$timescale 1ns $end\n$scope module mcu_fpga_lab $end\n";
    wave_write(head,strlen(head));
    char line[96];
    for(int i=0;i<circuit.ns;i++) {
        int n=snprintf(line,sizeof(line),"$var wire %d s%d %s $end\n",circuit.signals[i].width,i,circuit.signals[i].name);
        wave_write(line,n);
    }
    head="$upscope $end\n$enddefinitions $end\n"; wave_write(head,strlen(head)); return true;
}
static void simulate(void) {
    lab_io_stop();
    snprintf(report,sizeof(report),"OK: simulation completed.\n");
    FIL f; UINT got=0;
    if(f_open(&f,"project.v",FA_READ)!=FR_OK) {
        snprintf(report,sizeof(report),"ERROR: cannot open project.v\n"); return;
    }
    FRESULT rc=f_read(&f,source,SOURCE_LIMIT,&got);
    bool too_big=f_size(&f)>SOURCE_LIMIT; f_close(&f);
    if(rc!=FR_OK || too_big || memchr(source,0,got)) {
        snprintf(report,sizeof(report),"ERROR: invalid source or source exceeds 16 KiB.\n"); return;
    }
    source[got]=0; char name[VS_NAME];
    if(!vs_module_end(source,name)) {snprintf(report,sizeof(report),"ERROR: cannot locate top module.\n"); return;}
    size_t end=vs_design_end(source); char saved=source[end]; source[end]=0;
    int compiled=vs_compile(&circuit,source); source[end]=saved;
    if(compiled) {
        snprintf(report,sizeof(report),"COMPILE ERROR: %.220s\n",circuit.error);
        printf("%s",report); return;
    }
    printf("Compiled %d signals, %d nodes\n",circuit.ns,circuit.nn);
    bool recording=wave_open(), success=true;
    uint32_t in[VS_MAX_SIGNALS]={0},state[VS_MAX_SIGNALS]={0},prev[VS_MAX_SIGNALS]={0},out[VS_MAX_SIGNALS];
    if(vs_has_code(source+end)) {
        vs_tb_result result;
        if(vs_testbench(&circuit,source+end,name,&result,recording?trace_wave:NULL,NULL)) {
            printf("Testbench error: %s\n",circuit.error); success=false;
        } else {
            printf("Testbench: %u checks, %u failures\n",result.checks,result.failures);
            success=!result.failures;
            snprintf(report,sizeof(report),"Testbench: %u checks, %u failures.\n",result.checks,result.failures);
        }
    } else if(circuit.seq_count) {
        if(circuit.clock<0) {printf("Use a testbench for internal clocks\n"); success=false;}
        else for(unsigned cycle=0;cycle<=16;cycle++) {
            for(int i=0;i<circuit.ns;i++) if(circuit.signals[i].kind==1 && i!=circuit.clock)
                in[i]=(cycle&1)?(circuit.signals[i].width==32?UINT32_MAX:(1u<<circuit.signals[i].width)-1):0;
            in[circuit.clock]=0;
            if(vs_event(&circuit,in,prev,state,out)) {success=false; break;}
            memcpy(prev,out,circuit.ns*sizeof(*prev));
            if(cycle) {in[circuit.clock]=1; if(vs_event(&circuit,in,prev,state,out)) {success=false; break;}}
            memcpy(prev,out,circuit.ns*sizeof(*prev));
            if(recording) trace_wave(NULL,cycle,out);
            printf("cycle=%u ",cycle);
            for(int i=0;i<circuit.ns;i++) if(circuit.signals[i].kind==2) printf("%s=%" PRIu32 " ",circuit.signals[i].name,out[i]);
            printf("\n");
        }
    } else {
        int inputs[VS_MAX_SIGNALS], count=0, bits=0;
        for(int i=0;i<circuit.ns;i++) if(circuit.signals[i].kind==1) {
            inputs[count++]=i; bits+=circuit.signals[i].width;
        }
        unsigned total=(bits<=4)?(1u<<bits):8u;
        for(unsigned sample=0;sample<total;sample++) {
            if(bits<=4) {
                unsigned shift=0;
                for(int j=0;j<count;j++) {
                    int w=circuit.signals[inputs[j]].width;
                    in[inputs[j]]=(sample>>shift)&((1u<<w)-1);
                    shift+=w;
                }
            } else {
                for(int j=0;j<count;j++) {
                    int w=circuit.signals[inputs[j]].width;
                    uint32_t m=w==32?UINT32_MAX:((1u<<w)-1);
                    in[inputs[j]]=(sample&1)?m:0;
                }
            }
            if(vs_eval(&circuit,in,out)) {success=false; break;}
            if(recording) trace_wave(NULL,sample,out);
        }
    }
    if(recording) {
        if(f_close(&wave)!=FR_OK) wave_failed=true;
        if(success && !wave_failed) {f_unlink("wave.vcd"); if(f_rename("wave.tmp","wave.vcd")!=FR_OK) f_unlink("wave.tmp");}
        else f_unlink("wave.tmp");
    }
    if(success && !vs_has_code(source+end)) lab_io_start(&circuit,source);
    if(!success) snprintf(report,sizeof(report),"ERROR: simulation or testbench failed. See UART for details.\n");
    else if(!recording || wave_failed) snprintf(report,sizeof(report),"OK: simulation completed. Waveform unavailable or exceeds 16 KiB.\n");
}
static void run_and_report(void) {
    lab_wireless_configure();
    simulate();
    size_t used=strlen(report);
    snprintf(report+used,sizeof(report)-used,"Boot self-test: %s\n",selftest_ok?"PASS":"FAIL");
    used=strlen(report);
    snprintf(report+used,sizeof(report)-used,"Wireless chip: %s\n",lab_wireless_present()?"detected":"absent or unavailable");
    FIL f; UINT wrote;
    if(f_open(&f,"status.txt",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK) {
        f_write(&f,report,strlen(report),&wrote); f_close(&f);
    }
}
static bool boot_selftest(void) {
    const char *design=
        "module top(input clk, input [1:0] addr, input [7:0] d, output [7:0] q); "
        "ram u(.clk(clk),.addr(addr),.d(d),.q(q)); endmodule "
        "module ram(input clk, input [1:0] addr, input [7:0] d, output [7:0] q); "
        "reg [7:0] mem [0:3]; always @(posedge clk) mem[addr]<=d*2; "
        "assign q=mem[addr]; endmodule";
    uint32_t in[VS_MAX_SIGNALS]={0}, prev[VS_MAX_SIGNALS]={0};
    uint32_t state[VS_MAX_SIGNALS]={0}, out[VS_MAX_SIGNALS];
    if(vs_compile(&circuit,design)) return false;
    in[0]=1; in[1]=2; in[2]=21;
    if(vs_event(&circuit,in,prev,state,out) || out[3]!=42) return false;
    return vs_compile(&circuit,"module bad(output y); assign y=missing; endmodule")!=0 &&
           strstr(circuit.error,"column")!=NULL;
}
static bool mount_disk(void) {return f_mount(&fs,"",1)==FR_OK;}
static bool format_disk(void) {
    memset(lab_disk,0,LAB_DISK_BYTES);
    BYTE work[4096] __attribute__((aligned(4)));
    MKFS_PARM opts={.fmt=FM_FAT|FM_SFD,.n_fat=1};
    if(f_mkfs("",&opts,work,sizeof(work))!=FR_OK || !mount_disk()) return false;
    FIL f; UINT wrote;
    if(f_open(&f,"project.v",FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK) return false;
    bool ok=f_write(&f,initial,sizeof(initial)-1,&wrote)==FR_OK && wrote==sizeof(initial)-1;
    f_close(&f); return ok;
}
void tud_msc_inquiry_cb(uint8_t lun,uint8_t vendor[8],uint8_t product[16],uint8_t rev[4]) {
    (void)lun; memcpy(vendor,"MCU Lab ",8); memcpy(product,"Pico Storage    ",16); memcpy(rev,"0300",4);
}
bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    (void)lun; if(ejected || !disk_ready) {tud_msc_set_sense(0,0x02,0x3a,0); return false;} return true;
}
void tud_msc_capacity_cb(uint8_t lun,uint32_t *count,uint16_t *size) {
    (void)lun; *count=LAB_DISK_BYTES/512; *size=512;
}
int32_t tud_msc_read10_cb(uint8_t lun,uint32_t lba,uint32_t offset,void *buf,uint32_t size) {
    (void)lun; uint64_t pos=(uint64_t)lba*512+offset;
    if(ejected || !disk_ready || pos+size>LAB_DISK_BYTES) return -1;
    memcpy(buf,lab_disk+(size_t)pos,size); return (int32_t)size;
}
int32_t tud_msc_write10_cb(uint8_t lun,uint32_t lba,uint32_t offset,uint8_t *buf,uint32_t size) {
    (void)lun; uint64_t pos=(uint64_t)lba*512+offset;
    if(ejected || !disk_ready || pos+size>LAB_DISK_BYTES) return -1;
    memcpy(lab_disk+(size_t)pos,buf,size); dirty=true; return (int32_t)size;
}
bool tud_msc_start_stop_cb(uint8_t lun,uint8_t power,bool start,bool load_eject) {
    (void)lun; (void)power;
    if(load_eject && !start && !ejected) {
        ejected=true; run_pending=true; commit_after=time_us_64()+300000;
    }
    return true;
}
int32_t tud_msc_scsi_cb(uint8_t lun,uint8_t const cmd[16],void *buf,uint16_t size) {
    (void)lun; (void)buf; (void)size;
    if(cmd[0]==0x35) return 0; // SYNCHRONIZE CACHE, committed on eject.
    tud_msc_set_sense(0,0x05,0x20,0); return -1;
}
void tud_umount_cb(void) {
    if(dirty && !ejected) {ejected=true; run_pending=true; commit_after=time_us_64()+300000;}
}
static __attribute__((noreturn,used,noinline)) void application(void) {
    stdio_init_all();
    tusb_init();
    for(int i=0;i<100;i++) {tud_task_ext(0,false); tight_loop_contents();}
    selftest_ok=boot_selftest();
    printf("Simulator self-test: %s\n",selftest_ok?"PASS":"FAIL");
    bool loaded=lab_storage_load();
    bool fs_ready=false;
    if(!loaded) {
        fs_ready=format_disk();
        if(!fs_ready) printf("Filesystem format failed\n");
    } else {
        fs_ready=mount_disk();
        if(!fs_ready) printf("Stored filesystem invalid; preserving flash\n");
    }
    if(fs_ready) {
        f_mount(NULL,"",0);
        if(!loaded && !lab_storage_save()) printf("Initial storage save failed\n");
    }
    disk_ready=fs_ready;
    printf("USB drive ready. Save project.v and safely eject to run. Reconnect to view wave.vcd.\n");
    uint64_t usb_warmup=time_us_64()+500000;
    while(time_us_64()<usb_warmup) {
        tud_task_ext(0,false);
        tight_loop_contents();
    }
    lab_wireless_init();
    if(fs_ready && mount_disk()) {
        run_and_report(); f_mount(NULL,"",0);
        if(!lab_storage_save()) printf("Initial status save failed\n");
    }
    for(;;) {
        tud_task_ext(0,false);
        if(run_pending && time_us_64()>=commit_after) {
            run_pending=false;
            if(dirty && !lab_storage_save()) printf("Storage commit failed\n");
            else {
                dirty=false;
                if(mount_disk()) {
                    run_and_report(); f_mount(NULL,"",0);
                    if(!lab_storage_save()) printf("Waveform commit failed\n");
                } else printf("Filesystem mount failed; saved host image preserved\n");
            }
        }
        lab_wireless_poll();
        lab_io_poll();
        tight_loop_contents();
    }
}
// The parser needs a larger stack than the RP2040's default scratch-bank stack.
static uint8_t app_stack[32768] __attribute__((aligned(8),used));
__attribute__((naked,noreturn)) int main(void) {
    __asm volatile("ldr r0, =app_stack\n"
                   "ldr r1, =32768\n"
                   "add r0, r1\n"
                   "mov sp, r0\n"
                   "bl application\n"
                   "b .\n");
}
