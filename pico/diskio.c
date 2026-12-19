#include "storage.h"
#include "ff.h"
#include "diskio.h"
#include <string.h>
DSTATUS disk_initialize(BYTE pdrv) { return pdrv?STA_NOINIT:0; }
DSTATUS disk_status(BYTE pdrv) { return pdrv?STA_NOINIT:0; }
DRESULT disk_read(BYTE pdrv, BYTE *buf, LBA_t sector, UINT count) {
    if(pdrv || !count || sector>=LAB_DISK_BYTES/512 || count>LAB_DISK_BYTES/512-sector) return RES_PARERR;
    memcpy(buf,lab_disk+sector*512,count*512); return RES_OK;
}
DRESULT disk_write(BYTE pdrv, const BYTE *buf, LBA_t sector, UINT count) {
    if(pdrv || !count || sector>=LAB_DISK_BYTES/512 || count>LAB_DISK_BYTES/512-sector) return RES_PARERR;
    memcpy(lab_disk+sector*512,buf,count*512); return RES_OK;
}
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buf) {
    if(pdrv) return RES_PARERR;
    switch(cmd) {
    case CTRL_SYNC: return RES_OK;
    case GET_SECTOR_COUNT: *(LBA_t *)buf=LAB_DISK_BYTES/512; return RES_OK;
    case GET_SECTOR_SIZE: *(WORD *)buf=512; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD *)buf=1; return RES_OK;
    default: return RES_PARERR;
    }
}
