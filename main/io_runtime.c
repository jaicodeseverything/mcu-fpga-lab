#include "io_runtime.h"
#include "wifi_runtime.h"
#include "ble_runtime.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#define MAX_MAP 12
typedef struct {int signal, pin, pwm_hz;} mapping;
static struct {
    const vs_circuit *c;
    mapping map[MAX_MAP];
    int count, clock, hz, pwm_index, configured;
    int pll_clk, pll_lock, pll_mul, pll_div, pll_hz;
    uint32_t pll_ticks;
    int w_present, w_connected, w_rx, w_tx;
    int b_present, b_connected, b_rx, b_tx;
    int c_present, c_connected, c_rx, c_tx;
    bool last_tx, last_ble_tx, last_bt_tx;
    TaskHandle_t task;
    esp_timer_handle_t timer;
    SemaphoreHandle_t stopped;
    volatile bool stopping;
} io;
static const char *TAG="fpga_io";

static int signal_id(const vs_circuit *c,const char *name) {
    for(int i=0;i<c->ns;i++) if(!strcmp(name,c->signals[i].name)) return i;
    return -1;
}
// Restrict to a conservative set of pins. Board-specific connections still require review.
#if CONFIG_IDF_TARGET_ESP32
static int allowed_pin(int pin) {
    return (pin==4||pin==5||(pin>=12&&pin<=19)||(pin>=21&&pin<=23)||(pin>=25&&pin<=27)||pin==32||pin==33);
}
#else
static int allowed_pin(int pin) {return pin>=4 && pin<=18;}
#endif
static int parse(const vs_circuit *c,const char *src) {
    io.clock=-1; io.hz=10; io.pwm_index=-1;
    io.pll_clk=-1; io.pll_lock=-1; io.pll_mul=1; io.pll_div=1; io.pll_hz=0; io.pll_ticks=0;
    io.w_present=io.w_connected=io.w_rx=io.w_tx=-1;
    io.b_present=io.b_connected=io.b_rx=io.b_tx=-1;
    io.c_present=io.c_connected=io.c_rx=io.c_tx=-1;
    while(*src) {
        const char *end=strchr(src,'\n'); if(!end) end=src+strlen(src);
        const char *p=src; while(p<end && isspace((unsigned char)*p)) p++;
        if(end-p>=4 && p[0]=='/' && p[1]=='/') {
            p+=2; while(p<end && isspace((unsigned char)*p)) p++;
            if(p<end && *p=='@') {
                char line[128], cmd[16], name[32], extra; int pin=0,hz=0;
                size_t n=(size_t)(end-p);
                if(n>=sizeof(line)) return -1;
                memcpy(line,p,n); line[n]=0;
                int fields=sscanf(line,"%15s %31s %d %d %c",cmd,name,&pin,&hz,&extra);
                int id=fields>=2?signal_id(c,name):-1;
                if(id<0) return -1;
                if(!strcmp(cmd,"@clock")) {
                    if(fields!=3 || io.clock>=0 || c->signals[id].kind!=1 ||
                       c->signals[id].width!=1 || pin<1 || pin>100) return -1;
                    io.clock=id; io.hz=pin;
                } else if(!strcmp(cmd,"@pll")) {
                    if(fields!=4 || io.pll_clk>=0 || c->signals[id].kind!=1 ||
                       c->signals[id].width!=1 || pin<1 || pin>32 || hz<1 || hz>32) return -1;
                    io.pll_clk=id; io.pll_mul=pin; io.pll_div=hz;
                } else if(!strcmp(cmd,"@pll_lock")) {
                    if(fields!=2 || io.pll_lock>=0 || c->signals[id].kind!=1 ||
                       c->signals[id].width!=1) return -1;
                    io.pll_lock=id;
                } else if(!strcmp(cmd,"@wifi_present") || !strcmp(cmd,"@wifi_connected") ||
                          !strcmp(cmd,"@wifi_rx") || !strcmp(cmd,"@wifi_tx")) {
                    int *slot=!strcmp(cmd,"@wifi_present")?&io.w_present:
                              !strcmp(cmd,"@wifi_connected")?&io.w_connected:
                              !strcmp(cmd,"@wifi_rx")?&io.w_rx:&io.w_tx;
                    int kind=slot==&io.w_tx?2:1;
                    if(fields!=2 || *slot>=0 || c->signals[id].kind!=kind ||
                       c->signals[id].width!=1) return -1;
                    *slot=id;
                } else if(!strcmp(cmd,"@ble_present") || !strcmp(cmd,"@ble_connected") ||
                          !strcmp(cmd,"@ble_rx") || !strcmp(cmd,"@ble_tx")) {
                    int *slot=!strcmp(cmd,"@ble_present")?&io.b_present:
                              !strcmp(cmd,"@ble_connected")?&io.b_connected:
                              !strcmp(cmd,"@ble_rx")?&io.b_rx:&io.b_tx;
                    int kind=slot==&io.b_tx?2:1;
                    if(fields!=2 || *slot>=0 || c->signals[id].kind!=kind ||
                       c->signals[id].width!=1) return -1;
                    *slot=id;
                } else if(!strcmp(cmd,"@bt_present") || !strcmp(cmd,"@bt_connected") ||
                          !strcmp(cmd,"@bt_rx") || !strcmp(cmd,"@bt_tx")) {
                    int *slot=!strcmp(cmd,"@bt_present")?&io.c_present:
                              !strcmp(cmd,"@bt_connected")?&io.c_connected:
                              !strcmp(cmd,"@bt_rx")?&io.c_rx:&io.c_tx;
                    int kind=slot==&io.c_tx?2:1;
                    if(fields!=2 || *slot>=0 || c->signals[id].kind!=kind ||
                       c->signals[id].width!=1) return -1;
                    *slot=id;
                } else if(!strcmp(cmd,"@gpio") || !strcmp(cmd,"@pwm")) {
                    int pwm=!strcmp(cmd,"@pwm");
                    if(fields!=(pwm?4:3) || !allowed_pin(pin) || io.count==MAX_MAP) return -1;
                    if(pwm) {
                        if(io.pwm_index>=0 || c->signals[id].kind!=2 || c->signals[id].width>16 ||
                           hz<100 || hz>20000) return -1;
                        io.pwm_index=io.count;
                    } else if(c->signals[id].width!=1 ||
                              (c->signals[id].kind!=1 && c->signals[id].kind!=2)) return -1;
                    for(int j=0;j<io.count;j++) if(io.map[j].pin==pin || io.map[j].signal==id) return -1;
                    io.map[io.count++]=(mapping){id,pin,pwm?hz:0};
                } else return -1;
            }
        }
        src=*end?end+1:end;
    }
    if(io.pll_clk>=0) {
        int eff=(io.hz*io.pll_mul)/io.pll_div;
        if(eff<1) eff=1;
        if(eff>1000) eff=1000;
        io.pll_hz=eff;
        io.clock=io.pll_clk;
        io.hz=eff;
    }
    if(c->seq_count && io.clock>=0 && c->clock!=io.clock) return -1;
    for(int j=0;j<io.count;j++) if(io.map[j].signal==io.clock) return -1;
    return 0;
}
static void timer_tick(void *arg) {(void)arg; if(io.task) xTaskNotifyGive(io.task);}
static void output_values(const uint32_t *values) {
    for(int j=0;j<io.count;j++) {
        mapping m=io.map[j]; if(io.c->signals[m.signal].kind!=2) continue;
        if(m.pwm_hz) {
            unsigned w=io.c->signals[m.signal].width;
            uint32_t max=(UINT32_C(1)<<w)-1;
            uint32_t duty=(uint32_t)(((uint64_t)values[m.signal]*255)/max);
            ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,duty);
            ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
        } else gpio_set_level(m.pin,values[m.signal]&1);
    }
}
static void runner(void *arg) {
    (void)arg;
    uint32_t in[VS_MAX_SIGNALS]={0}, state[VS_MAX_SIGNALS]={0}, val[VS_MAX_SIGNALS], prev[VS_MAX_SIGNALS]={0};
    int high=0;
    while(!io.stopping) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        if(io.stopping) break;
        high=!high;
        for(int j=0;j<io.count;j++) {
            mapping m=io.map[j];
            if(io.c->signals[m.signal].kind==1) in[m.signal]=gpio_get_level(m.pin);
        }
        if(io.clock>=0) in[io.clock]=high;
        if(io.pll_lock>=0) {
            if(io.pll_ticks<4) io.pll_ticks++;
            in[io.pll_lock]=(io.pll_ticks>=4)?1:0;
        }
        lab_wifi_poll();
        if(io.w_present>=0) in[io.w_present]=lab_wifi_present();
        if(io.w_connected>=0) in[io.w_connected]=lab_wifi_connected();
        if(io.w_rx>=0) in[io.w_rx]=lab_wifi_rx();
        if(io.b_present>=0) in[io.b_present]=lab_ble_present();
        if(io.b_connected>=0) in[io.b_connected]=lab_ble_connected();
        if(io.b_rx>=0) in[io.b_rx]=lab_ble_rx();
        if(io.c_present>=0) in[io.c_present]=lab_bt_present();
        if(io.c_connected>=0) in[io.c_connected]=lab_bt_connected();
        if(io.c_rx>=0) in[io.c_rx]=lab_bt_rx();
        int rc=vs_event(io.c,in,prev,state,val);
        if(!rc) {
            memcpy(prev,val,io.c->ns*sizeof(*prev));
            output_values(val);
            if(io.w_tx>=0) {
                bool bit=(val[io.w_tx]&1)!=0;
                if(bit!=io.last_tx && lab_wifi_connected()) {lab_wifi_tx(bit); io.last_tx=bit;}
            }
            if(io.b_tx>=0) {
                bool bit=(val[io.b_tx]&1)!=0;
                if(bit!=io.last_ble_tx && lab_ble_connected()) {lab_ble_tx(bit); io.last_ble_tx=bit;}
            }
            if(io.c_tx>=0) {
                bool bit=(val[io.c_tx]&1)!=0;
                if(bit!=io.last_bt_tx && lab_bt_connected()) {lab_bt_tx(bit); io.last_bt_tx=bit;}
            }
        }
        else {ESP_LOGE(TAG,"Runtime evaluation failed; stopping output updates");
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY); break;}
    }
    xSemaphoreGive(io.stopped);
    vTaskDelete(NULL);
}
void io_stop(void) {
    if(io.timer) {esp_timer_stop(io.timer); esp_timer_delete(io.timer); io.timer=NULL;}
    if(io.task) {
        io.stopping=true; xTaskNotifyGive(io.task);
        xSemaphoreTake(io.stopped,portMAX_DELAY); io.task=NULL;
    }
    if(io.stopped) {vSemaphoreDelete(io.stopped); io.stopped=NULL;}
    for(int j=0;j<io.configured;j++) {
        if(io.map[j].pwm_hz) ledc_stop(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,0);
        gpio_reset_pin(io.map[j].pin);
    }
    lab_ble_stop();
    lab_bt_stop();
    memset(&io,0,sizeof(io));
}
void io_start(const vs_circuit *c,const char *source) {
    io_stop();
    io.c=c;
    if(parse(c,source)) {ESP_LOGE(TAG,"Invalid IO directive; physical IO disabled"); io_stop(); return;}
    bool want_ble=(io.b_present>=0 || io.b_connected>=0 || io.b_rx>=0 || io.b_tx>=0);
    bool want_bt=(io.c_present>=0 || io.c_connected>=0 || io.c_rx>=0 || io.c_tx>=0);
    if(!io.count && io.clock<0 && io.pll_clk<0 && io.pll_lock<0 && io.w_present<0 && io.w_connected<0 && io.w_rx<0 && io.w_tx<0 && !want_ble && !want_bt) return;
    if(io.pll_hz>0) ESP_LOGI(TAG,"PLL configured: *%d/%d -> %d Hz",io.pll_mul,io.pll_div,io.pll_hz);
    if(want_ble) lab_ble_start();
    if(want_bt) lab_bt_start();
    if(c->seq_count && io.clock<0) {ESP_LOGE(TAG,"Clocked IO needs @clock name Hz"); io_stop(); return;}
    for(int j=0;j<io.count;j++) {
        mapping m=io.map[j];
        esp_err_t err=ESP_OK;
        if(m.pwm_hz) {
            ledc_timer_config_t t={.speed_mode=LEDC_LOW_SPEED_MODE,.duty_resolution=LEDC_TIMER_8_BIT,
                .timer_num=LEDC_TIMER_0,.freq_hz=m.pwm_hz,.clk_cfg=LEDC_AUTO_CLK};
            err=ledc_timer_config(&t);
            if(err==ESP_OK) {
                ledc_channel_config_t ch={.gpio_num=m.pin,.speed_mode=LEDC_LOW_SPEED_MODE,
                    .channel=LEDC_CHANNEL_0,.timer_sel=LEDC_TIMER_0,.duty=0,.hpoint=0};
                err=ledc_channel_config(&ch);
            }
        } else {
            int output=c->signals[m.signal].kind==2;
            if(output) gpio_set_level(m.pin,0);
            gpio_config_t cfg={.pin_bit_mask=UINT64_C(1)<<m.pin,.mode=output?GPIO_MODE_OUTPUT:GPIO_MODE_INPUT,
                .pull_up_en=GPIO_PULLUP_DISABLE,.pull_down_en=GPIO_PULLDOWN_DISABLE,.intr_type=GPIO_INTR_DISABLE};
            err=gpio_config(&cfg);
        }
        if(err!=ESP_OK) {ESP_LOGE(TAG,"GPIO/PWM configuration failed: %s",esp_err_to_name(err)); io_stop(); return;}
        io.configured++;
    }
    io.stopped=xSemaphoreCreateBinary();
    if(!io.stopped || xTaskCreate(runner,"fpga_io",12288,NULL,5,&io.task)!=pdPASS) {
        ESP_LOGE(TAG,"Cannot start IO task"); io_stop(); return;
    }
    const esp_timer_create_args_t args={.callback=timer_tick,.name="fpga_tick"};
    if(esp_timer_create(&args,&io.timer)!=ESP_OK ||
       esp_timer_start_periodic(io.timer,500000/io.hz)!=ESP_OK) {
        ESP_LOGE(TAG,"Cannot start IO timer"); io_stop(); return;
    }
    ESP_LOGI(TAG,"Physical IO enabled: %d mappings, software clock %d Hz",io.count,io.hz);
}
