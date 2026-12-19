#include "wireless.h"
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "cyw43.h"
#include "ff.h"
#include "lwip/udp.h"
#include "lwip/ip_addr.h"
#include "lwip/pbuf.h"
#include <stdio.h>
#include <string.h>

static bool present, joining, connected, rx_bit;
static struct udp_pcb *socket_pcb;
static ip_addr_t peer;
static void receive(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                    const ip_addr_t *addr, u16_t port) {
    (void)arg; (void)pcb; (void)addr; (void)port;
    uint8_t b;
    if(p && pbuf_copy_partial(p,&b,1,0)==1) rx_bit=(b&1)!=0;
    if(p) pbuf_free(p);
}
void lab_wireless_init(void) {
    bool unused=false;
    if(cyw43_arch_init()!=0) return;
    // Unlike arch_init, gpio_get actually powers up the bus and checks the
    // chip's SPI test register and loads its firmware (SDK cyw43_ensure_up).
    present=cyw43_gpio_get(&cyw43_state,CYW43_WL_GPIO_LED_PIN,&unused)==0;
    if(!present) {
        cyw43_arch_deinit();
        const unsigned pins[]={23,24,25,29};
        for(unsigned i=0;i<sizeof(pins)/sizeof(pins[0]);i++) gpio_deinit(pins[i]);
    }
    printf("CYW43439: %s\n",present?"available":"not detected");
}
static void stop_join(void) {
    if(socket_pcb) {udp_remove(socket_pcb); socket_pcb=NULL;}
    if(joining && present) cyw43_arch_disable_sta_mode();
    joining=false; connected=false; rx_bit=false;
}
void lab_wireless_configure(void) {
    stop_join();
    if(!present) return;
    // wifi.txt contains three lines: SSID, password (empty for open), peer IPv4.
    FIL f; char buf[256]; UINT n=0;
    if(f_open(&f,"wifi.txt",FA_READ)!=FR_OK) return;
    bool ok=f_read(&f,buf,sizeof(buf)-1,&n)==FR_OK && f_size(&f)<sizeof(buf);
    f_close(&f);
    if(!ok || memchr(buf,0,n)) return;
    buf[n]=0;
    char *lines[3]; char *p=buf;
    for(int i=0;i<3;i++) {
        lines[i]=p;
        char *e=strchr(p,'\n');
        if(!e && i<2) return;
        if(e) *e=0;
        size_t len=strlen(p); if(len && p[len-1]=='\r') p[len-1]=0;
        if(e) p=e+1;
    }
    if(!*lines[0] || strlen(lines[0])>32 || strlen(lines[1])>63 ||
       !ipaddr_aton(lines[2],&peer) || !IP_IS_V4(&peer)) return;
    cyw43_arch_enable_sta_mode();
    int rc=cyw43_arch_wifi_connect_async(lines[0],*lines[1]?lines[1]:NULL,
                        *lines[1]?CYW43_AUTH_WPA2_AES_PSK:CYW43_AUTH_OPEN);
    memset(buf,0,sizeof(buf));
    joining=rc==0;
}
void lab_wireless_poll(void) {
    if(!present) return;
    cyw43_arch_poll();
    if(!joining) return;
    int s=cyw43_tcpip_link_status(&cyw43_state,CYW43_ITF_STA);
    connected=s==CYW43_LINK_UP;
    if(connected && !socket_pcb) {
        socket_pcb=udp_new();
        if(socket_pcb && udp_bind(socket_pcb,IP_ADDR_ANY,4242)==ERR_OK)
            udp_recv(socket_pcb,receive,NULL);
        else {if(socket_pcb) udp_remove(socket_pcb); socket_pcb=NULL;}
    }
}
bool lab_wireless_present(void) {return present;}
bool lab_wireless_connected(void) {return connected;}
bool lab_wireless_rx(void) {return rx_bit;}
void lab_wireless_tx(bool bit) {
    if(!connected || !socket_pcb) return;
    struct pbuf *p=pbuf_alloc(PBUF_TRANSPORT,1,PBUF_RAM);
    if(!p) return;
    *(uint8_t *)p->payload=bit?1:0;
    udp_sendto(socket_pcb,p,&peer,4242); pbuf_free(p);
}
