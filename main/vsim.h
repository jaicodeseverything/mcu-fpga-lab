#pragma once
#include <stdint.h>
#define VS_MAX_SIGNALS 64
#define VS_MAX_NODES 256
#define VS_NAME 32
typedef struct { char name[VS_NAME]; int kind, root, width, is_reg, sequential, driver; } vs_signal;
typedef struct { int op, a, b, c, width; uint32_t value; } vs_node;
typedef struct {
    vs_signal signals[VS_MAX_SIGNALS];
    vs_node nodes[VS_MAX_NODES];
    int ns, nn, clock, seq_count;
    char error[160];
} vs_circuit;
int vs_compile(vs_circuit *c, const char *source);
int vs_eval(const vs_circuit *c, const uint32_t *inputs, uint32_t *values);
// State is indexed by signal. Registers start at zero in this simulator.
int vs_eval_state(const vs_circuit *c, const uint32_t *inputs, const uint32_t *state, uint32_t *values);
// Advance all registers simultaneously on one explicit rising edge.
int vs_step(const vs_circuit *c, const uint32_t *inputs, uint32_t *state, uint32_t *values);
