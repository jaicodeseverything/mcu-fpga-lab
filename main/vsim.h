#pragma once
#include <stddef.h>
#include <stdint.h>
#define VS_MAX_SIGNALS 64
#define VS_MAX_NODES 768
#define VS_NAME 32
#define VS_MAX_MEMORIES 8
typedef struct { char name[VS_NAME]; int base, depth, width; } vs_memory;
typedef struct { char name[VS_NAME]; int kind, root, width, is_reg, sequential, driver, edge, edge2; } vs_signal;
typedef struct { int op, a, b, c, width; uint32_t value; } vs_node;
typedef struct {
    vs_signal signals[VS_MAX_SIGNALS];
    vs_node nodes[VS_MAX_NODES];
    vs_memory memories[VS_MAX_MEMORIES];
    int nmem;
    int ns, nn, clock, seq_count;
    char error[160];
} vs_circuit;
int vs_compile(vs_circuit *c, const char *source);
int vs_eval(const vs_circuit *c, const uint32_t *inputs, uint32_t *values);
// State is indexed by signal. Registers start at zero in this simulator.
int vs_eval_state(const vs_circuit *c, const uint32_t *inputs, const uint32_t *state, uint32_t *values);
// Advance all registers simultaneously on one explicit rising edge.
int vs_step(const vs_circuit *c, const uint32_t *inputs, uint32_t *state, uint32_t *values);
// Settle logic and apply detected edges simultaneously, including derived clocks.
int vs_event(const vs_circuit *c, const uint32_t *inputs, const uint32_t *previous,
             uint32_t *state, uint32_t *values);
// Locate the optional testbench after the design modules. Returns source length if absent.
size_t vs_design_end(const char *source);
// Locate the end of the first module, ignoring comments. Returns 0 on failure.
size_t vs_module_end(const char *source, char name[VS_NAME]);
typedef void (*vs_trace_fn)(void *arg, uint64_t time, const uint32_t *values);
typedef struct {unsigned checks, failures, events; uint64_t time;} vs_tb_result;
// Run a bounded, single-instance testbench following the DUT module.
// The testbench must use matching signal names and named port connections.
int vs_testbench(vs_circuit *c, const char *source, const char *dut_name,
                 vs_tb_result *result, vs_trace_fn trace, void *arg);
int vs_has_code(const char *source);
