#include "storage.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/regs/addressmap.h"
#include <string.h>
#include <stdio.h>

#define SLOT_A 0x1d0000u
#define SLOT_B 0x1e2000u
#define HEADER_BYTES 4096u
#define MAGIC 0x4d464c31u
typedef struct { uint32_t magic, generation, crc, size; } header;
uint8_t lab_disk[LAB_DISK_BYTES] __attribute__((aligned(4)));
static int active = -1;
static uint32_t generation;
static uint32_t crc32_bytes(const uint8_t *data, unsigned size) {
    uint32_t crc=~0u;
    while(size--) {
        crc^=*data++;
        for(int i=0;i<8;i++) crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);
    }
    return ~crc;
}
static uint32_t slot(int i) { return i?SLOT_B:SLOT_A; }
static bool valid(int i, header *out) {
    const uint8_t *base=(const uint8_t *)(XIP_BASE+slot(i));
    memcpy(out,base,sizeof(*out));
    return out->magic==MAGIC && out->size==LAB_DISK_BYTES &&
           out->crc==crc32_bytes(base+HEADER_BYTES,LAB_DISK_BYTES);
}
bool lab_storage_load(void) {
    header a={0},b={0}; bool va=valid(0,&a), vb=valid(1,&b);
    if(!va && !vb) return false;
    active=va && (!vb || (int32_t)(a.generation-b.generation)>0)?0:1;
    generation=active?b.generation:a.generation;
    memcpy(lab_disk,(const void *)(XIP_BASE+slot(active)+HEADER_BYTES),LAB_DISK_BYTES);
    return true;
}
bool lab_storage_save(void) {
    extern char __flash_binary_end;
    if((uintptr_t)&__flash_binary_end > XIP_BASE+SLOT_A) return false;
    int next=active==0?1:0;
    uint32_t offset=slot(next);
    uint8_t page[FLASH_PAGE_SIZE] __attribute__((aligned(4)));
    memset(page,0xff,sizeof(page));
    header h={MAGIC,generation+1,crc32_bytes(lab_disk,LAB_DISK_BYTES),LAB_DISK_BYTES};
    memcpy(page,&h,sizeof(h));
    uint32_t irq=save_and_disable_interrupts();
    flash_range_erase(offset,HEADER_BYTES+LAB_DISK_BYTES);
    flash_range_program(offset+HEADER_BYTES,lab_disk,LAB_DISK_BYTES);
    flash_range_program(offset,page,sizeof(page));  // Commit header last.
    restore_interrupts(irq);
    header check;
    if(!valid(next,&check)) return false;
    active=next; generation=h.generation;
    return true;
}
