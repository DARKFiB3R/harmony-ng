#ifndef HARMONY_IR_TABLES_MMAP_H
#define HARMONY_IR_TABLES_MMAP_H

#include "ir_tables.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Native-endian, 4-byte-aligned MAP_SHARED mmap format ("HIRM") for sharing
 * the ~71 KB IR protocol table read-only between hub_daemon and hub_rf with
 * zero heap allocation and zero duplicated .rodata.
 */
#define IR_TABLES_MMAP_MAGIC "HIRM"
#define IR_TABLES_MMAP_FORMAT 1
#define IR_TABLES_MMAP_PATH_DEFAULT "/data/harmony/ir_protocols.bin"

typedef struct {
    char magic[4];           /* "HIRM" */
    uint16_t format;         /* IR_TABLES_MMAP_FORMAT */
    uint8_t big_endian;      /* 1 = big-endian (MIPS32 AR9330), 0 = little-endian */
    uint8_t reserved;
    uint32_t counts[8];      /* atoms, bit_encs, ir_segs, code_segs, seg_refs, seg_ids_len, proto_names_len, protos */
    uint32_t offsets[8];     /* byte offset of each array from start of file (4-byte aligned) */
    uint32_t sizes[4];       /* sizeof(ir_atom_slice_t), sizeof(ir_ir_seg_t), sizeof(ir_seg_ref_t), sizeof(ir_proto_def_t) */
    uint32_t total_bytes;    /* total file size including trailing CRC-32 */
} ir_tables_mmap_hdr_t;

/* Maps path read-only (MAP_SHARED) and fills *out. Returns 0 on success, -1 on failure. */
int ir_tables_mmap_open(const char *path, ir_tables_t *out);

/* Loads once from HARMONY_IR_TABLES_PATH or IR_TABLES_MMAP_PATH_DEFAULT (or empty table on failure). */
const ir_tables_t *ir_tables_mmap_default(void);

#ifdef __cplusplus
}
#endif

#endif /* HARMONY_IR_TABLES_MMAP_H */
