#pragma once
#include <stdint.h>
#include <stdbool.h>
#define LAB_DISK_BYTES (64u * 1024u)
#define LAB_SECTOR_BYTES 512u
extern uint8_t lab_disk[LAB_DISK_BYTES];
bool lab_storage_load(void);
bool lab_storage_save(void);
