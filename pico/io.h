#pragma once
#include "vsim.h"
void lab_io_stop(void);
void lab_io_start(const vs_circuit *c,const char *source);
void lab_io_poll(void);
