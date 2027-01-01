/* The IR protocol table file the Hub's programs map (tools/gen_ir_tables_bin.c, ir_tables_mmap.c):
 * every record is the compiled one, and a file that is cut, changed, of the other byte order or
 * with an array outside it is refused.
 *
 * test_ir_tables_mmap <file of this computer's byte order> <file of the other one> */
#include "ir_protocols_gen.h"
#include "ir_tables_mmap.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char s_path[512];

/* Opens the first len bytes of buf as a file */
static int opens(const uint8_t *buf, size_t len) {
    FILE *f = fopen(s_path, "wb");
    assert(f && fwrite(buf, 1, len, f) == len && fclose(f) == 0);
    ir_tables_t t;
    return ir_tables_mmap_open(s_path, &t) == 0;
}

/* The same with a header changed and its checksum made right again */
static int opens_with(const uint8_t *buf, size_t len, int array, uint32_t offset, uint32_t count) {
    uint8_t *b = malloc(len);
    assert(b);
    memcpy(b, buf, len);
    ir_tables_mmap_hdr_t *h = (ir_tables_mmap_hdr_t *)b;
    h->offsets[array] = offset;
    h->counts[array] = count;
    uint32_t crc = ir_tables_crc32(b, len - 4);
    memcpy(b + len - 4, &crc, 4);
    int rc = opens(b, len);
    free(b);
    return rc;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    snprintf(s_path, sizeof(s_path), "%s.test", argv[1]);
    const ir_tables_t want = IR_TABLES_FROM_GEN;
    ir_tables_t t;
    assert(ir_tables_mmap_open(argv[1], &t) == 0);
    assert(t.atom_count == want.atom_count && t.bit_enc_count == want.bit_enc_count && t.ir_seg_count == want.ir_seg_count);
    assert(t.code_seg_count == want.code_seg_count && t.seg_ref_count == want.seg_ref_count);
    assert(t.seg_ids_len == want.seg_ids_len && t.proto_names_len == want.proto_names_len && t.proto_count == want.proto_count);
    assert(memcmp(t.atom_pool, want.atom_pool, sizeof(ir_atom_pool)) == 0);
    assert(memcmp(t.seg_ids, want.seg_ids, want.seg_ids_len) == 0);
    assert(memcmp(t.proto_names, want.proto_names, want.proto_names_len) == 0);
/* field by field: the padding between them is not compared */
#define SAME(arr, i, field) assert(t.arr[i].field == want.arr[i].field)
    for (size_t i = 0; i < want.bit_enc_count; i++) { SAME(bit_encs, i, off); SAME(bit_encs, i, len); }
    for (size_t i = 0; i < want.code_seg_count; i++) { SAME(code_segs, i, off); SAME(code_segs, i, len); }
    for (size_t i = 0; i < want.ir_seg_count; i++) {
        SAME(ir_segs, i, hdr_off); SAME(ir_segs, i, hdr_len); SAME(ir_segs, i, trl_off); SAME(ir_segs, i, trl_len);
        SAME(ir_segs, i, enc_off); SAME(ir_segs, i, num_syms); SAME(ir_segs, i, bits_per_sym);
        SAME(ir_segs, i, toggle_pos); SAME(ir_segs, i, total_us);
    }
    for (size_t i = 0; i < want.seg_ref_count; i++) {
        SAME(seg_refs, i, id_off); SAME(seg_refs, i, is_ir); SAME(seg_refs, i, idx);
    }
    for (size_t i = 0; i < want.proto_count; i++) {
        SAME(protos, i, carrier_hz); SAME(protos, i, name_off); SAME(protos, i, seg_off); SAME(protos, i, seg_len);
    }

    static uint8_t buf[IR_TABLES_MAX_BYTES + 1];
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    const size_t len = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    assert(len > sizeof(ir_tables_mmap_hdr_t) && opens(buf, len));
    const size_t cuts[] = {0, 4, sizeof(ir_tables_mmap_hdr_t), len / 2, len - 4, len - 1};
    for (size_t i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) assert(!opens(buf, cuts[i]));
    buf[len / 2] ^= 1;
    assert(!opens(buf, len));
    buf[len / 2] ^= 1;

    const ir_tables_mmap_hdr_t h = *(const ir_tables_mmap_hdr_t *)buf;
    for (int a = 0; a < 8; a++) {
        assert(opens_with(buf, len, a, h.offsets[a], h.counts[a]));
        assert(!opens_with(buf, len, a, h.offsets[a] + 1, 0));         /* not aligned */
        assert(!opens_with(buf, len, a, (uint32_t)len, 0));            /* starts after the end */
        assert(!opens_with(buf, len, a, h.offsets[a], (uint32_t)len)); /* ends after the end */
        assert(!opens_with(buf, len, a, h.offsets[a], 0x40000001u));   /* its size passes 32 bits */
    }
    assert(ir_tables_mmap_open(argv[2], &t) != 0);
    assert(ir_tables_mmap_open("/nonexistent/ir_protocols.bin", &t) != 0);
    remove(s_path);
    printf("test_ir_tables_mmap: OK (%zu protocols)\n", want.proto_count);
    return 0;
}
