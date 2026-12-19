#include "tusb.h"
#include "pico/unique_id.h"
#include <string.h>
static tusb_desc_device_t const device={
    .bLength=sizeof(tusb_desc_device_t), .bDescriptorType=TUSB_DESC_DEVICE,
    .bcdUSB=0x0200, .bDeviceClass=0, .bDeviceSubClass=0, .bDeviceProtocol=0,
    .bMaxPacketSize0=CFG_TUD_ENDPOINT0_SIZE, .idVendor=0xCafe, .idProduct=0x4010,
    .bcdDevice=0x0100, .iManufacturer=1, .iProduct=2, .iSerialNumber=3, .bNumConfigurations=1
};
uint8_t const *tud_descriptor_device_cb(void) { return (uint8_t const *)&device; }
enum { CONFIG_LEN=TUD_CONFIG_DESC_LEN+TUD_MSC_DESC_LEN };
static uint8_t const config[]={
    TUD_CONFIG_DESCRIPTOR(1,1,0,CONFIG_LEN,0,100),
    TUD_MSC_DESCRIPTOR(0,0,0x01,0x81,64)
};
uint8_t const *tud_descriptor_configuration_cb(uint8_t index) { (void)index; return config; }
uint16_t const *tud_descriptor_string_cb(uint8_t index,uint16_t langid) {
    (void)langid;
    static uint16_t desc[33];
    const char *strings[]={"","MCU FPGA Lab","MCU FPGA Lab Pico W",""};
    unsigned n=0;
    if(!index) { desc[1]=0x0409; n=1; }
    else if(index==3) {
        char id[PICO_UNIQUE_BOARD_ID_SIZE_BYTES*2+1];
        pico_get_unique_board_id_string(id,sizeof(id));
        n=strlen(id); for(unsigned i=0;i<n;i++) desc[i+1]=(uint8_t)id[i];
    } else if(index<4) {
        n=strlen(strings[index]); if(n>32) n=32;
        for(unsigned i=0;i<n;i++) desc[i+1]=(uint8_t)strings[index][i];
    } else return NULL;
    desc[0]=(TUSB_DESC_STRING<<8)|(2*n+2); return desc;
}
