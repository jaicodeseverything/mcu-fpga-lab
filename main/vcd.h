#pragma once
#include "vsim.h"
#include <stdio.h>
typedef struct { FILE *file; const vs_circuit *c; uint64_t last; int started, failed; } vcd_writer;
int vcd_open(vcd_writer *w, const char *path, const vs_circuit *c);
void vcd_sample(void *writer, uint64_t time, const uint32_t *values);
int vcd_close(vcd_writer *w);
