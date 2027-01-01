/* The compiled IR protocol table for hub_rf, which packs it for the screen remotes (ir_tables.h).
 * With IR_TABLES_NO_BUILTIN, loads the shared MAP_SHARED HIRM table instead (no duplicate .rodata). */
#include "ir_tables.h"
#ifndef IR_TABLES_NO_BUILTIN
#include "ir_protocols_gen.h"

static const ir_tables_t s_builtin = IR_TABLES_FROM_GEN;

const ir_tables_t *ir_tables_builtin(void) {
    return &s_builtin;
}
#else
#include "ir_tables_mmap.h"

const ir_tables_t *ir_tables_builtin(void) {
    return ir_tables_mmap_default();
}
#endif
