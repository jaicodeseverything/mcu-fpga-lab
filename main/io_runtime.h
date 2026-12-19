#pragma once
#include "vsim.h"
// Only explicit source directives enable physical IO. Errors leave IO disabled.
void io_start(const vs_circuit *c, const char *source);
void io_stop(void);
