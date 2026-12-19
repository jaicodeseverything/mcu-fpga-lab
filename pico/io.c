#include "io.h"
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "wireless.h"
#include "bt_runtime.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct {int signal,pin,pwm_hz; unsigned slice,channel,wrap;} mapping;
static struct {
    const vs_circuit *c;
    mapping map[12];
    int count,clock,hz,enabled,led,cyw,w_present,w_connected,w_rx,w_tx;
    int pll_clk,pll_lock,pll_mul,pll_div,pll_hz;
    uint32_t pll_ticks;
    int b_present,b_connected,b_rx,b_tx;
    int c_present,c_connected,c_rx,c_tx;
    bool last_tx,last_ble_tx,last_bt_tx;
    uint32_t in[VS_MAX_SIGNALS],state[VS_MAX_SIGNALS],previous[VS_MAX_SIGNALS];
    uint64_t next;
    bool high;
} io;
static int signal_id(const vs_circuit *c,const char *name) {
    for(int i=0;i<c->ns;i++) if(!strcmp(c->signals[i].name,name)) return i;
    return -1;
}
void lab_io_stop(void) {
    for(int j=0;j<io.count;j++) {
        mapping m=io.map[j];
        if(m.pwm_hz) pwm_set_enabled(m.slice,false);
        gpio_deinit(m.pin);
    }
    if(io.led>=0 && !lab_wireless_present()) gpio_deinit(25);
    lab_bt_stop();
    memset(&io,0,sizeof(io)); io.clock=-1; io.led=-1; io.hz=10;
    io.pll_clk=-1; io.pll_lock=-1; io.pll_mul=1; io.pll_div=1; io.pll_hz=0; io.pll_ticks=0;
    io.w_present=io.w_connected=io.w_rx=io.w_tx=-1;
    io.b_present=io.b_connected=io.b_rx=io.b_tx=-1;
    io.c_present=io.c_connected=io.c_rx=io.c_tx=-1;
}
void lab_io_start(const vs_circuit *c,const char *source) {
    lab_io_stop(); io.c=c;
    for(const char *s=source;*s;) {
        const char *end=strchr(s,'\n'); if(!end) end=s+strlen(s);
        const char *p=s; while(p<end && isspace((unsigned char)*p)) p++;
        if(end-p>=4 && p[0]=='/' && p[1]=='/') {
            p+=2; while(p<end && isspace((unsigned char)*p)) p++;
            if(p<end && *p=='@') {
                char line[128],cmd[16],name[32],extra; int pin=0,hz=0;
                size_t len=end-p;
                if(len>=sizeof(line)) goto bad;
                memcpy(line,p,len); line[len]=0;
                int fields=sscanf(line,"%15s %31s %d %d %c",cmd,name,&pin,&hz,&extra);
                int id=fields>=2?signal_id(c,name):-1;
                if(id<0) goto bad;
                const vs_signal *sig=&c->signals[id];
                if(!strcmp(cmd,"@clock")) {
                    if(fields!=3 || io.clock>=0 || sig->kind!=1 || sig->width!=1 || pin<1 || pin>100) goto bad;
                    io.clock=id; io.hz=pin;
                } else if(!strcmp(cmd,"@pll")) {
                    if(fields!=4 || io.pll_clk>=0 || sig->kind!=1 || sig->width!=1 || pin<1 || pin>32 || hz<1 || hz>32) goto bad;
                    io.pll_clk=id; io.pll_mul=pin; io.pll_div=hz;
                } else if(!strcmp(cmd,"@pll_lock")) {
                    if(fields!=2 || io.pll_lock>=0 || sig->kind!=1 || sig->width!=1) goto bad;
                    io.pll_lock=id;
                } else if(!strcmp(cmd,"@pico_led")) {
                    if(fields!=2 || io.led>=0 || sig->kind!=2 || sig->width!=1) goto bad;
                    io.led=id;
                } else if(!strcmp(cmd,"@wifi_present") || !strcmp(cmd,"@wifi_connected") || !strcmp(cmd,"@wifi_rx") || !strcmp(cmd,"@wifi_tx")) {
                    int *slot=!strcmp(cmd,"@wifi_present")?&io.w_present:
                              !strcmp(cmd,"@wifi_connected")?&io.w_connected:
                              !strcmp(cmd,"@wifi_rx")?&io.w_rx:&io.w_tx;
                    int kind=slot==&io.w_tx?2:1;
                    if(fields!=2 || *slot>=0 || sig->kind!=kind || sig->width!=1) goto bad;
                    *slot=id;
                } else if(!strcmp(cmd,"@ble_present") || !strcmp(cmd,"@ble_connected") || !strcmp(cmd,"@ble_rx") || !strcmp(cmd,"@ble_tx")) {
                    int *slot=!strcmp(cmd,"@ble_present")?&io.b_present:
                              !strcmp(cmd,"@ble_connected")?&io.b_connected:
                              !strcmp(cmd,"@ble_rx")?&io.b_rx:&io.b_tx;
                    int kind=slot==&io.b_tx?2:1;
                    if(fields!=2 || *slot>=0 || sig->kind!=kind || sig->width!=1) goto bad;
                    *slot=id;
                } else if(!strcmp(cmd,"@bt_present") || !strcmp(cmd,"@bt_connected") || !strcmp(cmd,"@bt_rx") || !strcmp(cmd,"@bt_tx")) {
                    int *slot=!strcmp(cmd,"@bt_present")?&io.c_present:
                              !strcmp(cmd,"@bt_connected")?&io.c_connected:
                              !strcmp(cmd,"@bt_rx")?&io.c_rx:&io.c_tx;
                    int kind=slot==&io.c_tx?2:1;
                    if(fields!=2 || *slot>=0 || sig->kind!=kind || sig->width!=1) goto bad;
                    *slot=id;
                } else if(!strcmp(cmd,"@gpio") || !strcmp(cmd,"@pwm")) {
                    int pwm=!strcmp(cmd,"@pwm");
                    if(fields!=(pwm?4:3) || pin<2 || pin>22 || io.count>=12) goto bad;
                    if(pwm && (sig->kind!=2 || sig->width>16 || hz<100 || hz>20000)) goto bad;
                    if(!pwm && (sig->width!=1 || (sig->kind!=1 && sig->kind!=2))) goto bad;
                    for(int j=0;j<io.count;j++) if(io.map[j].pin==pin || io.map[j].signal==id ||
                        (pwm && io.map[j].pwm_hz)) goto bad;
                    io.map[io.count++]=(mapping){.signal=id,.pin=pin,.pwm_hz=pwm?hz:0};
                } else goto bad;
            }
        }
        s=*end?end+1:end;
    }
    if(io.pll_clk>=0) {
        int eff=(io.hz*io.pll_mul)/io.pll_div;
        if(eff<1) eff=1;
        if(eff>1000) eff=1000;
        io.pll_hz=eff;
        io.clock=io.pll_clk;
        io.hz=eff;
        printf("PLL configured: *%d/%d -> %d Hz\n",io.pll_mul,io.pll_div,io.pll_hz);
    }
    if(io.clock>=0) for(int j=0;j<io.count;j++) if(io.map[j].signal==io.clock) goto bad;
    bool want_ble=(io.b_present>=0 || io.b_connected>=0 || io.b_rx>=0 || io.b_tx>=0);
    bool want_bt=(io.c_present>=0 || io.c_connected>=0 || io.c_rx>=0 || io.c_tx>=0);
    if(!io.count && io.clock<0 && io.pll_clk<0 && io.pll_lock<0 && io.led<0 && io.w_present<0 && io.w_connected<0 && io.w_rx<0 && io.w_tx<0 && !want_ble && !want_bt) return;
    if(want_ble || want_bt) lab_bt_start(want_ble, want_bt);
    if(io.led>=0) {
        if(lab_wireless_present()) cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN,0);
        else {gpio_init(25); gpio_set_dir(25,GPIO_OUT); gpio_put(25,0);}
    }
    for(int j=0;j<io.count;j++) {
        mapping *m=&io.map[j];
        if(m->pwm_hz) {
            uint32_t clk=clock_get_hz(clk_sys);
            uint32_t div=(clk+(uint32_t)m->pwm_hz*65536u-1)/((uint32_t)m->pwm_hz*65536u);
            if(div<1) div=1;
            uint32_t period=clk/(div*(uint32_t)m->pwm_hz);
            if(!period || period>65536 || div>255) goto bad;
            m->slice=pwm_gpio_to_slice_num(m->pin); m->channel=pwm_gpio_to_channel(m->pin); m->wrap=period-1;
            gpio_set_function(m->pin,GPIO_FUNC_PWM);
            pwm_config cfg=pwm_get_default_config();
            pwm_config_set_clkdiv(&cfg,(float)div); pwm_config_set_wrap(&cfg,m->wrap);
            pwm_init(m->slice,&cfg,false); pwm_set_chan_level(m->slice,m->channel,0); pwm_set_enabled(m->slice,true);
        } else {
            gpio_init(m->pin);
            if(c->signals[m->signal].kind==2) {gpio_put(m->pin,0); gpio_set_dir(m->pin,GPIO_OUT);}
            else gpio_set_dir(m->pin,GPIO_IN);
        }
    }
    io.enabled=1; io.next=time_us_64(); printf("Physical IO enabled\n"); return;
bad:
    printf("Invalid IO directive or hardware initialization failed\n"); lab_io_stop();
}
void lab_io_poll(void) {
    if(!io.enabled) return;
    uint64_t now=time_us_64();
    if(now<io.next) return;
    io.next=now+500000u/(unsigned)io.hz; io.high=!io.high;
    for(int j=0;j<io.count;j++) {
        mapping m=io.map[j];
        if(io.c->signals[m.signal].kind==1) io.in[m.signal]=gpio_get(m.pin);
    }
    if(io.clock>=0) io.in[io.clock]=io.high;
    if(io.pll_lock>=0) {
        if(io.pll_ticks<4) io.pll_ticks++;
        io.in[io.pll_lock]=(io.pll_ticks>=4)?1:0;
    }
    if(io.w_present>=0) io.in[io.w_present]=lab_wireless_present();
    if(io.w_connected>=0) io.in[io.w_connected]=lab_wireless_connected();
    if(io.w_rx>=0) io.in[io.w_rx]=lab_wireless_rx();
    if(io.b_present>=0) io.in[io.b_present]=lab_ble_present();
    if(io.b_connected>=0) io.in[io.b_connected]=lab_ble_connected();
    if(io.b_rx>=0) io.in[io.b_rx]=lab_ble_rx();
    if(io.c_present>=0) io.in[io.c_present]=lab_bt_present();
    if(io.c_connected>=0) io.in[io.c_connected]=lab_bt_connected();
    if(io.c_rx>=0) io.in[io.c_rx]=lab_bt_rx();
    uint32_t val[VS_MAX_SIGNALS];
    if(vs_event(io.c,io.in,io.previous,io.state,val)) {printf("IO event limit reached\n"); lab_io_stop(); return;}
    memcpy(io.previous,val,io.c->ns*sizeof(*val));
    for(int j=0;j<io.count;j++) {
        mapping m=io.map[j]; if(io.c->signals[m.signal].kind!=2) continue;
        if(m.pwm_hz) {
            int w=io.c->signals[m.signal].width; uint32_t max=(1u<<w)-1;
            pwm_set_chan_level(m.slice,m.channel,(uint16_t)(((uint64_t)val[m.signal]*m.wrap)/max));
        } else gpio_put(m.pin,val[m.signal]&1);
    }
    if(io.led>=0) {
        if(lab_wireless_present()) cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN,val[io.led]&1);
        else gpio_put(25,val[io.led]&1);
    }
    if(io.w_tx>=0) {
        bool bit=(val[io.w_tx]&1)!=0;
        if(bit!=io.last_tx && lab_wireless_connected()) {lab_wireless_tx(bit); io.last_tx=bit;}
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
