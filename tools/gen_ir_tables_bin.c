/*
 * gen_ir_tables_bin.c - Emit a native-endian, 4-byte-aligned "HIRM" IR protocol
 * table file for MAP_SHARED mmap sharing between hub_daemon and hub_rf.
 *
 * Usage: gen_ir_tables_bin [--be|--le] <out.bin>
 * (Compiled on the build host; writes exact target struct layout.)
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../payload/source/ir_protocols_gen.h"
#include "../payload/source/ir_tables_mmap.h"

static int g_be = 1;

static uint32_t crc32_ieee(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int j = 0; j < 8; j++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void put16(uint8_t *p, uint16_t v) {
    if (g_be) {
        p[0] = (uint8_t)(v >> 8);
        p[1] = (uint8_t)v;
    } else {
        p[0] = (uint8_t)v;
        p[1] = (uint8_t)(v >> 8);
    }
}

static void put32(uint8_t *p, uint32_t v) {
    if (g_be) {
        p[0] = (uint8_t)(v >> 24);
        p[1] = (uint8_t)(v >> 16);
        p[2] = (uint8_t)(v >> 8);
        p[3] = (uint8_t)v;
    } else {
        p[0] = (uint8_t)v;
        p[1] = (uint8_t)(v >> 8);
        p[2] = (uint8_t)(v >> 16);
        p[3] = (uint8_t)(v >> 24);
    }
}

static size_t align4(size_t x) { return (x + 3u) & ~3u; }

int main(int argc, char **argv) {
    const char *out_path = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--be") == 0) g_be = 1;
        else if (strcmp(argv[i], "--le") == 0) g_be = 0;
        else out_path = argv[i];
    }
    if (!out_path) {
        fprintf(stderr, "Usage: %s [--be|--le] <out.bin>\n", argv[0]);
        return 2;
    }

    const ir_tables_t t = IR_TABLES_FROM_GEN;
    /* The Hub maps the records as they are: this computer must lay them out as its compiler does */
    _Static_assert(sizeof(ir_atom_slice_t) == 4, "ir_atom_slice_t");
    _Static_assert(sizeof(ir_ir_seg_t) == 20, "ir_ir_seg_t");
    _Static_assert(sizeof(ir_seg_ref_t) == 6, "ir_seg_ref_t");
    _Static_assert(sizeof(ir_proto_def_t) == 12, "ir_proto_def_t");
    const size_t sz_slice = sizeof(ir_atom_slice_t);
    const size_t sz_irseg = sizeof(ir_ir_seg_t);
    const size_t sz_ref   = sizeof(ir_seg_ref_t);
    const size_t sz_proto = sizeof(ir_proto_def_t);

    uint32_t counts[8] = {
        (uint32_t)t.atom_count, (uint32_t)t.bit_enc_count, (uint32_t)t.ir_seg_count, (uint32_t)t.code_seg_count,
        (uint32_t)t.seg_ref_count, (uint32_t)t.seg_ids_len, (uint32_t)t.proto_names_len, (uint32_t)t.proto_count
    };
    size_t elem_sz[8] = { 4, sz_slice, sz_irseg, sz_slice, sz_ref, 1, 1, sz_proto };
    uint32_t offsets[8];
    size_t pos = align4(sizeof(ir_tables_mmap_hdr_t));
    for (int i = 0; i < 8; i++) {
        offsets[i] = (uint32_t)pos;
        pos = align4(pos + (size_t)counts[i] * elem_sz[i]);
    }
    size_t total = pos + 4;
    uint8_t *buf = calloc(1, total);
    if (!buf) return 1;

    /* Write header using explicit target endianness */
    memcpy(buf, IR_TABLES_MMAP_MAGIC, 4);
    put16(buf + 4, IR_TABLES_MMAP_FORMAT);
    buf[6] = (uint8_t)(g_be ? 1 : 0);
    buf[7] = 0;
    size_t hp = 8;
    for (int i = 0; i < 8; i++, hp += 4) put32(buf + hp, counts[i]);
    for (int i = 0; i < 8; i++, hp += 4) put32(buf + hp, offsets[i]);
    put32(buf + hp, (uint32_t)sz_slice); hp += 4;
    put32(buf + hp, (uint32_t)sz_irseg); hp += 4;
    put32(buf + hp, (uint32_t)sz_ref);   hp += 4;
    put32(buf + hp, (uint32_t)sz_proto); hp += 4;
    put32(buf + hp, (uint32_t)total);

    /* 0: atom_pool */
    for (size_t i = 0; i < t.atom_count; i++) put32(buf + offsets[0] + i * 4, (uint32_t)t.atom_pool[i]);
    /* 1: bit_encs */
    for (size_t i = 0; i < t.bit_enc_count; i++) {
        uint8_t *p = buf + offsets[1] + i * sz_slice;
        put16(p + offsetof(ir_atom_slice_t, off), t.bit_encs[i].off);
        p[offsetof(ir_atom_slice_t, len)] = t.bit_encs[i].len;
    }
    /* 2: ir_segs */
    for (size_t i = 0; i < t.ir_seg_count; i++) {
        uint8_t *p = buf + offsets[2] + i * sz_irseg;
        put16(p + offsetof(ir_ir_seg_t, hdr_off), t.ir_segs[i].hdr_off);
        p[offsetof(ir_ir_seg_t, hdr_len)] = t.ir_segs[i].hdr_len;
        put16(p + offsetof(ir_ir_seg_t, trl_off), t.ir_segs[i].trl_off);
        p[offsetof(ir_ir_seg_t, trl_len)] = t.ir_segs[i].trl_len;
        put16(p + offsetof(ir_ir_seg_t, enc_off), t.ir_segs[i].enc_off);
        put16(p + offsetof(ir_ir_seg_t, num_syms), t.ir_segs[i].num_syms);
        p[offsetof(ir_ir_seg_t, bits_per_sym)] = t.ir_segs[i].bits_per_sym;
        p[offsetof(ir_ir_seg_t, toggle_pos)] = t.ir_segs[i].toggle_pos;
        put32(p + offsetof(ir_ir_seg_t, total_us), t.ir_segs[i].total_us);
    }
    /* 3: code_segs */
    for (size_t i = 0; i < t.code_seg_count; i++) {
        uint8_t *p = buf + offsets[3] + i * sz_slice;
        put16(p + offsetof(ir_atom_slice_t, off), t.code_segs[i].off);
        p[offsetof(ir_atom_slice_t, len)] = t.code_segs[i].len;
    }
    /* 4: seg_refs */
    for (size_t i = 0; i < t.seg_ref_count; i++) {
        uint8_t *p = buf + offsets[4] + i * sz_ref;
        put16(p + offsetof(ir_seg_ref_t, id_off), t.seg_refs[i].id_off);
        p[offsetof(ir_seg_ref_t, is_ir)] = t.seg_refs[i].is_ir;
        put16(p + offsetof(ir_seg_ref_t, idx), t.seg_refs[i].idx);
    }
    /* 5, 6: string pools */
    memcpy(buf + offsets[5], t.seg_ids, t.seg_ids_len);
    memcpy(buf + offsets[6], t.proto_names, t.proto_names_len);
    /* 7: protos */
    for (size_t i = 0; i < t.proto_count; i++) {
        uint8_t *p = buf + offsets[7] + i * sz_proto;
        put32(p + offsetof(ir_proto_def_t, carrier_hz), t.protos[i].carrier_hz);
        put16(p + offsetof(ir_proto_def_t, name_off), t.protos[i].name_off);
        put16(p + offsetof(ir_proto_def_t, seg_off), t.protos[i].seg_off);
        p[offsetof(ir_proto_def_t, seg_len)] = t.protos[i].seg_len;
    }

    uint32_t crc = crc32_ieee(buf, total - 4);
    put32(buf + total - 4, crc);

    FILE *f = fopen(out_path, "wb");
    if (!f) { perror(out_path); free(buf); return 1; }
    if (fwrite(buf, 1, total, f) != total) { perror("fwrite"); fclose(f); free(buf); return 1; }
    fclose(f);
    free(buf);
    printf("Generated %s (%zu bytes, %s)\n", out_path, total, g_be ? "BE" : "LE");
    return 0;
}
