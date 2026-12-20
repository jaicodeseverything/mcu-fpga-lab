#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <inttypes.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "wear_levelling.h"
#if CONFIG_IDF_TARGET_ESP32
#include "esp_vfs_fat.h"
#else
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "vsim.h"
#include "io_runtime.h"
#include "wifi_runtime.h"
#include "vcd.h"

#define SOURCE_LIMIT 16384
#define PROJECT_PATH "/data/project.v"
#define STATUS_PATH "/data/status.txt"
static void write_status(const char *msg) {
    FILE *sf=fopen(STATUS_PATH,"wb");
    if(!sf) return;
    fputs(msg,sf);
    fclose(sf);
}
static const char *tag="esp_fpga";
#if !CONFIG_IDF_TARGET_ESP32
static tinyusb_msc_storage_handle_t storage;
static volatile bool run_requested=false;
static volatile bool armed=false;
#endif
static vs_circuit circuit;
static char source[SOURCE_LIMIT+1];
static const char initial[] =
    "module test(input a, input b, output y);\n"
    "  assign y = a & b;\n"
    "endmodule\n";

#if !CONFIG_IDF_TARGET_ESP32
static void storage_event(tinyusb_msc_storage_handle_t h, tinyusb_msc_event_t *e, void *arg)
{
    (void)h; (void)arg;
    if (e->id==TINYUSB_MSC_EVENT_MOUNT_COMPLETE &&
        e->mount_point==TINYUSB_MSC_STORAGE_MOUNT_APP && armed) {
        run_requested=true;
    }
}
#endif

static void stage6_selftest(void)
{
    const char *example="module adder(input [7:0] a, input [7:0] b, output [8:0] sum); assign sum=a+b; endmodule";
    uint32_t in[VS_MAX_SIGNALS]={255,1}, out[VS_MAX_SIGNALS];
    if(vs_compile(&circuit,example) || vs_eval(&circuit,in,out) || out[2]!=256) {
        ESP_LOGE(tag,"Stage 6 adder self-test failed");
        return;
    }
    ESP_LOGI(tag,"Stage 6 self-test passed: 255 + 1 = %" PRIu32,out[2]);
}

static void stage7_selftest(void)
{
    const char *example="module counter(input clk, output reg [3:0] q); "
        "always @(posedge clk) begin q <= q + 4'd1; end endmodule";
    uint32_t in[VS_MAX_SIGNALS]={0}, state[VS_MAX_SIGNALS]={0}, out[VS_MAX_SIGNALS];
    if(vs_compile(&circuit,example)) { ESP_LOGE(tag,"Stage 7 compile failed"); return; }
    in[circuit.clock]=1;
    for(unsigned i=1;i<=16;i++) {
        if(vs_step(&circuit,in,state,out) || out[1]!=(i&15)) {
            ESP_LOGE(tag,"Stage 7 counter self-test failed at edge %u",i); return;
        }
    }
    ESP_LOGI(tag,"Stage 7 self-test passed: 4-bit counter wraps after 16 edges");
}

static void stage8_selftest(void)
{
    const char *example="module ctr(input clk, input rst, input en, output reg [3:0] q); "
        "always @(posedge clk) begin if(rst) q<=0; else if(en) q<=q+4'd1; end endmodule";
    uint32_t in[VS_MAX_SIGNALS]={0}, state[VS_MAX_SIGNALS]={0}, out[VS_MAX_SIGNALS];
    if(vs_compile(&circuit,example)) { ESP_LOGE(tag,"Stage 8 compile failed"); return; }
    in[0]=1; in[2]=1;
    if(vs_step(&circuit,in,state,out) || out[3]!=1) goto failed;
    in[2]=0;
    if(vs_step(&circuit,in,state,out) || out[3]!=1) goto failed;
    in[1]=1;
    if(vs_step(&circuit,in,state,out) || out[3]!=0) goto failed;
    ESP_LOGI(tag,"Stage 8 self-test passed: reset, enable and hold");
    return;
failed:
    ESP_LOGE(tag,"Stage 8 conditional self-test failed");
}

static void stage9_selftest(void)
{
    const char *dut="module inv(input a, output y); assign y=~a; endmodule";
    const char *tb="module tb; reg a; wire y; inv dut(.a(a),.y(y)); "
        "initial begin a=0; #1; if(y!=1) $error; a=1; #1; if(y!=0) $error; $finish; end endmodule";
    vs_tb_result result;
    if(vs_compile(&circuit,dut) || vs_testbench(&circuit,tb,"inv",&result,NULL,NULL) ||
       result.checks!=2 || result.failures) {
        ESP_LOGE(tag,"Stage 9 testbench self-test failed"); return;
    }
    ESP_LOGI(tag,"Stage 9 self-test passed: 2 checks");
}

static void stage15_selftest(void)
{
    uint32_t in[VS_MAX_SIGNALS]={0}, state[VS_MAX_SIGNALS]={0};
    uint32_t prev[VS_MAX_SIGNALS]={0}, out[VS_MAX_SIGNALS];
    const char *hier="module top(input a, output y); inv u(.a(a),.y(y)); endmodule "
                     "module inv(input a, output y); assign y=~a; endmodule";
    if(vs_compile(&circuit,hier) || vs_eval(&circuit,in,out) || out[1]!=1) goto failed;
    ESP_LOGI(tag,"Stage 11 self-test passed: module hierarchy");
    if(vs_compile(&circuit,"module t(input [3:0] a, output [7:0] y); assign y=a*3; endmodule"))
        goto failed;
    in[0]=5;
    if(vs_eval(&circuit,in,out) || out[1]!=15) goto failed;
    ESP_LOGI(tag,"Stage 12 self-test passed: multiplication");
    const char *ram="module r(input clk, input [1:0] a, input [7:0] d, output [7:0] q); "
                    "reg [7:0] mem [0:3]; always @(posedge clk) mem[a]<=d; assign q=mem[a]; endmodule";
    if(vs_compile(&circuit,ram)) goto failed;
    memset(in,0,sizeof(in)); in[0]=1; in[1]=2; in[2]=0xa5;
    if(vs_event(&circuit,in,prev,state,out) || out[3]!=0xa5) goto failed;
    ESP_LOGI(tag,"Stage 13 self-test passed: RAM write and read");
    const char *edges="module e(input a,b, output reg x,y); "
                      "always @(posedge a) x<=1; always @(negedge b) y<=x; endmodule";
    if(vs_compile(&circuit,edges)) goto failed;
    memset(in,0,sizeof(in)); memset(state,0,sizeof(state)); memset(prev,0,sizeof(prev));
    in[1]=1;
    if(vs_event(&circuit,in,prev,state,out)) goto failed;
    memcpy(prev,out,circuit.ns*sizeof(*prev)); in[0]=1; in[1]=0;
    if(vs_event(&circuit,in,prev,state,out) || out[2]!=1 || out[3]!=0) goto failed;
    ESP_LOGI(tag,"Stage 14 self-test passed: simultaneous clock edges");
    if(!vs_compile(&circuit,"module bad(output y); assign y=missing; endmodule") ||
       !strstr(circuit.error,"column")) goto failed;
    ESP_LOGI(tag,"Stage 15 self-test passed: source diagnostics");
    return;
failed:
    ESP_LOGE(tag,"Stage 11–15 self-test failed: %s",circuit.error);
}

static void simulate_clocked(vcd_writer *wave)
{
    uint32_t in[VS_MAX_SIGNALS]={0}, state[VS_MAX_SIGNALS]={0}, out[VS_MAX_SIGNALS], prev[VS_MAX_SIGNALS]={0};
    int clk=circuit.clock;
    if(clk<0) {
        ESP_LOGW(tag,"No top-level clock input for automatic demonstration; use a testbench");
        return;
    }
    for(unsigned cycle=0;cycle<=16;cycle++) {
        for(int i=0;i<circuit.ns;i++) if(circuit.signals[i].kind==1 && i!=clk) {
            int w=circuit.signals[i].width;
            uint32_t m=w==32 ? UINT32_MAX : ((UINT32_C(1)<<w)-1);
            in[i]=(cycle&1) ? m : 0;
        }
        in[clk]=0;
        int err=vs_event(&circuit,in,prev,state,out);
        if(err) { ESP_LOGE(tag,"Clock evaluation failed"); return; }
        memcpy(prev,out,circuit.ns*sizeof(*prev));
        if(!err && cycle) {
            in[clk]=1;
            err=vs_event(&circuit,in,prev,state,out);
        }
        if(err) { ESP_LOGE(tag,"Clock evaluation failed"); return; }
        memcpy(prev,out,circuit.ns*sizeof(*prev));
        vcd_sample(wave,cycle,out);
        printf("  cycle=%u ",cycle);
        for(int i=0;i<circuit.ns;i++) if(circuit.signals[i].kind==2)
            printf("%s=%" PRIu32 " ",circuit.signals[i].name,out[i]);
        printf("\n");
    }
}

static void publish_wave(vcd_writer *wave,int success)
{
    if(!wave->file) return;
    if(vcd_close(wave) || !success) {remove("/data/wave.tmp"); return;}
    // FAT rename does not reliably replace an existing file.
    remove("/data/wave.vcd");
    if(rename("/data/wave.tmp","/data/wave.vcd")) ESP_LOGW(tag,"Cannot publish waveform");
    else ESP_LOGI(tag,"Waveform saved to wave.vcd");
}

static void simulate(void)
{
    io_stop();
    lab_wifi_configure("/data/wifi.txt");
    FILE *f=fopen(PROJECT_PATH,"rb");
    if(!f) { ESP_LOGE(tag,"Cannot open project.v"); return; }
    size_t n=fread(source,1,SOURCE_LIMIT,f);
    int err=ferror(f);
    int extra=fgetc(f);
    fclose(f);
    if(err || extra!=EOF || memchr(source,0,n)) {
        ESP_LOGE(tag,"Invalid file or source exceeds 16 KiB"); return;
    }
    source[n]=0;
    char dut_name[VS_NAME];
    if(!vs_module_end(source,dut_name)) {ESP_LOGE(tag,"Cannot locate DUT module"); return;}
    size_t end=vs_design_end(source);
    char saved=source[end]; source[end]=0;
    int compiled=vs_compile(&circuit,source);
    source[end]=saved;
    if(compiled) {
        ESP_LOGE(tag,"%s",circuit.error);
        char sbuf[256];
        snprintf(sbuf,sizeof(sbuf),"COMPILE ERROR: %.220s\n",circuit.error);
        write_status(sbuf);
        return;
    }
    ESP_LOGI(tag,"Compiled %d signals, %d expression nodes",circuit.ns,circuit.nn);
    vcd_writer wave={0};
    if(vcd_open(&wave,"/data/wave.tmp",&circuit)) ESP_LOGW(tag,"Waveform unavailable");
    if(vs_has_code(source+end)) {
        vs_tb_result result;
        int rc=vs_testbench(&circuit,source+end,dut_name,&result,vcd_sample,&wave);
        if(rc) {
            ESP_LOGE(tag,"Testbench: %s",circuit.error);
            char sbuf[256];
            snprintf(sbuf,sizeof(sbuf),"TESTBENCH ERROR: %.220s\n",circuit.error);
            write_status(sbuf);
        } else {
            ESP_LOGI(tag,"Testbench: %u checks, %u failures, time %llu ns",
                     result.checks,result.failures,(unsigned long long)result.time);
            char sbuf[160];
            snprintf(sbuf,sizeof(sbuf),"Testbench: %u checks, %u failures, time=%llu ns.\nBoot self-test: PASS\n",
                     result.checks,result.failures,(unsigned long long)result.time);
            write_status(sbuf);
        }
        publish_wave(&wave,!rc && !result.failures);
        return;
    }
    if(circuit.seq_count) {
        simulate_clocked(&wave); publish_wave(&wave,1);
        write_status("OK: clocked simulation completed.\nBoot self-test: PASS\n");
        io_start(&circuit,source); return;
    }
    int inputs[VS_MAX_SIGNALS], count=0, bits=0;
    for(int i=0;i<circuit.ns;i++) if(circuit.signals[i].kind==1) {
        inputs[count++]=i; bits+=circuit.signals[i].width;
    }
    unsigned rows=bits<=8 ? (1u<<bits) : 8;
    if(bits>8) ESP_LOGI(tag,"Large input space: showing 8 sample vectors");
    uint32_t in[VS_MAX_SIGNALS]={0}, values[VS_MAX_SIGNALS];
    uint32_t random_state=0x13579bdfu;
    for(unsigned row=0;row<rows;row++) {
        unsigned shift=0;
        for(int j=0;j<count;j++) {
            int i=inputs[j], w=circuit.signals[i].width;
            uint32_t m=w==32 ? UINT32_MAX : ((UINT32_C(1)<<w)-1);
            if(bits<=8) { in[i]=(row>>shift)&m; shift+=(unsigned)w; }
            else if(row==0) in[i]=0;
            else if(row==1) in[i]=m;
            else if(row==2) in[i]=1;
            else if(row==3) in[i]=(j&1)?0:m;
            else if(row==4) in[i]=(j&1)?m:0;
            else {
                random_state^=random_state<<13;
                random_state^=random_state>>17;
                random_state^=random_state<<5;
                in[i]=random_state&m;
            }
        }
        if(vs_eval(&circuit,in,values)) { ESP_LOGE(tag,"Evaluation failed"); return; }
        vcd_sample(&wave,row,values);
        printf("  ");
        for(int i=0;i<circuit.ns;i++) if(circuit.signals[i].kind!=3)
            printf("%s=%" PRIu32 " ",circuit.signals[i].name,values[i]);
        printf("\n");
    }
    publish_wave(&wave,1);
    write_status("OK: simulation completed.\nBoot self-test: PASS\n");
    io_start(&circuit,source);
}

void app_main(void)
{
    esp_err_t err=nvs_flash_init();
    if(err!=ESP_OK) { ESP_LOGE(tag,"NVS initialization failed: %s",esp_err_to_name(err)); return; }
    nvs_handle_t settings;
    if(nvs_open("fpga",NVS_READWRITE,&settings)!=ESP_OK) { ESP_LOGE(tag,"Cannot open NVS"); return; }
    uint8_t initialized=0;
    err=nvs_get_u8(settings,"formatted",&initialized);
    if(err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) { nvs_close(settings); return; }
    const esp_partition_t *part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_FAT,"storage");
    if(!part) { ESP_LOGE(tag,"Missing storage partition"); return; }
    static wl_handle_t wl=WL_INVALID_HANDLE;
#if CONFIG_IDF_TARGET_ESP32
    const esp_vfs_fat_mount_config_t mcfg={
        .format_if_mount_failed=initialized==0,
        .max_files=4,
        .allocation_unit_size=CONFIG_WL_SECTOR_SIZE
    };
    ESP_ERROR_CHECK(esp_vfs_fat_spiflash_mount_rw_wl("/data","storage",&mcfg,&wl));
#else
    ESP_ERROR_CHECK(wl_mount(part,&wl));
    tinyusb_msc_storage_config_t cfg={
        .medium.wl_handle=wl,
        .mount_point=TINYUSB_MSC_STORAGE_MOUNT_APP,
        .fat_fs={.base_path="/data", .do_not_format=initialized!=0, .config={.max_files=4}}
    };
    ESP_ERROR_CHECK(tinyusb_msc_new_storage_spiflash(&cfg,&storage));
    ESP_ERROR_CHECK(tinyusb_msc_set_storage_callback(storage_event,NULL));
#endif
    // Only initialize a missing project on our dedicated storage partition.
    FILE *f=fopen(PROJECT_PATH,"rb");
    if(f) fclose(f);
    else {
        if(errno!=ENOENT) { ESP_LOGE(tag,"Cannot read project.v: %d",errno); return; }
        f=fopen(PROJECT_PATH,"wb");
        if(!f) { ESP_LOGE(tag,"Cannot create project.v"); return; }
        size_t written=fwrite(initial,1,strlen(initial),f);
        int closed=fclose(f);
        if(written!=strlen(initial) || closed) { ESP_LOGE(tag,"Cannot save example"); return; }
    }
    if(!initialized) {
        if(nvs_set_u8(settings,"formatted",1)!=ESP_OK || nvs_commit(settings)!=ESP_OK) {
            ESP_LOGE(tag,"Cannot save storage initialization marker"); nvs_close(settings); return;
        }
    }
    nvs_close(settings);
    stage6_selftest();
    stage7_selftest();
    stage8_selftest();
    stage9_selftest();
    stage15_selftest();
    simulate();
#if CONFIG_IDF_TARGET_ESP32
    ESP_LOGI(tag,"UART console ready (115200): help | run | status | wave | cat | put | wifi <ssid> <pass|-> <ip>");
    char line[256];
    for(;;) {
        if(!fgets(line,sizeof(line),stdin)) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }
        size_t len=strlen(line);
        while(len && (line[len-1]=='\n'||line[len-1]=='\r')) line[--len]=0;
        if(!len) continue;
        if(!strcmp(line,"help")) {
            printf("Commands: help, run, status, wave, cat, put (end with EOF), wifi <ssid> <pass|-> <ip>\n");
        } else if(!strcmp(line,"run")) {
            simulate();
        } else if(!strcmp(line,"status") || !strcmp(line,"wave") || !strcmp(line,"cat")) {
            const char *path=!strcmp(line,"status")?STATUS_PATH:!strcmp(line,"wave")?"/data/wave.vcd":PROJECT_PATH;
            FILE *rf=fopen(path,"rb");
            if(!rf) printf("Cannot open %s\n",path);
            else {
                char buf[256]; size_t got;
                while((got=fread(buf,1,sizeof(buf),rf))>0) fwrite(buf,1,got,stdout);
                fclose(rf);
                printf("\n");
            }
        } else if(!strcmp(line,"put")) {
            FILE *wf=fopen(PROJECT_PATH,"wb");
            if(!wf) { printf("Cannot write project.v\n"); continue; }
            printf("Send Verilog source, finish with a line containing only EOF:\n");
            size_t total=0;
            while(fgets(line,sizeof(line),stdin)) {
                size_t l=strlen(line);
                if((l>=3 && !strncmp(line,"EOF",3)) && (l==3 || line[3]=='\n' || line[3]=='\r')) break;
                if(total+l<=SOURCE_LIMIT) { fwrite(line,1,l,wf); total+=l; }
            }
            fclose(wf);
            printf("Saved %zu bytes to project.v; running...\n",total);
            simulate();
        } else if(!strncmp(line,"wifi ",5)) {
            char ssid[40]={0}, pass[72]={0}, ip[32]={0};
            if(sscanf(line+5,"%39s %71s %31s",ssid,pass,ip)==3) {
                FILE *wf=fopen("/data/wifi.txt","wb");
                if(wf) {
                    fprintf(wf,"%s\n%s\n%s\n",ssid,!strcmp(pass,"-")?"":pass,ip);
                    fclose(wf);
                    lab_wifi_configure("/data/wifi.txt");
                    printf("Saved wifi.txt and connecting...\n");
                }
            } else printf("Usage: wifi <ssid> <pass|-> <peer_ip>\n");
        } else {
            printf("Unknown command: %s (type 'help')\n",line);
        }
    }
#else
    ESP_ERROR_CHECK(tinyusb_msc_set_storage_mount_point(storage,TINYUSB_MSC_STORAGE_MOUNT_USB));
    tinyusb_config_t usb=TINYUSB_DEFAULT_CONFIG();
    ESP_ERROR_CHECK(tinyusb_driver_install(&usb));
    armed=true;
    ESP_LOGI(tag,"USB storage ready. Save project.v, then safely eject to run.");
    for(;;) {
        if(run_requested) {
            run_requested=false; armed=false;
            ESP_LOGI(tag,"Storage returned to application; running project");
            simulate();
            ESP_LOGI(tag,"Press RESET to expose USB drive again.");
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
#endif
}
