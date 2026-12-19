#include "../pico/storage.h"
#include "ff.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
uint8_t lab_disk[LAB_DISK_BYTES];
int main(void) {
    BYTE work[4096]; FATFS fs; FIL f; UINT n;
    MKFS_PARM opts={.fmt=FM_FAT|FM_SFD,.n_fat=1};
    assert(f_mkfs("",&opts,work,sizeof(work))==FR_OK);
    assert(f_mount(&fs,"",1)==FR_OK);
    const char *source="module test(input a, output y); assign y=~a; endmodule";
    assert(f_open(&f,"project.v",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK);
    assert(f_write(&f,source,strlen(source),&n)==FR_OK && n==strlen(source));
    assert(f_close(&f)==FR_OK);
    assert(f_mount(NULL,"",0)==FR_OK);
    assert(f_mount(&fs,"",1)==FR_OK);
    char buf[128]={0};
    assert(f_open(&f,"project.v",FA_READ)==FR_OK);
    assert(f_read(&f,buf,sizeof(buf)-1,&n)==FR_OK && !strcmp(buf,source));
    assert(f_close(&f)==FR_OK);
    assert(f_open(&f,"status.txt",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK);
    assert(f_write(&f,"OK",2,&n)==FR_OK && n==2);
    assert(f_close(&f)==FR_OK);
    assert(f_rename("status.txt","result.txt")==FR_OK);
    puts("Pico FAT filesystem tests passed");
}
