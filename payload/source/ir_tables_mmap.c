#include "ir_tables_mmap.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int host_is_big_endian(void) {
    uint16_t x = 1;
    return *((const uint8_t *)&x) == 0;
}

int ir_tables_mmap_open(const char *path, ir_tables_t *out) {
    if (!path || !out) return -1;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < (off_t)(sizeof(ir_tables_mmap_hdr_t) + 4) ||
        st.st_size > (off_t)IR_TABLES_MAX_BYTES) {
        close(fd);
        return -1;
    }
    size_t len = (size_t)st.st_size;
    uint8_t *base = mmap(NULL, len, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (base == MAP_FAILED) return -1;

    const ir_tables_mmap_hdr_t *h = (const ir_tables_mmap_hdr_t *)base;
    if (memcmp(h->magic, IR_TABLES_MMAP_MAGIC, 4) != 0 ||
        h->format != IR_TABLES_MMAP_FORMAT ||
        h->big_endian != (uint8_t)host_is_big_endian() ||
        h->total_bytes != (uint32_t)len ||
        h->sizes[0] != sizeof(ir_atom_slice_t) ||
        h->sizes[1] != sizeof(ir_ir_seg_t) ||
        h->sizes[2] != sizeof(ir_seg_ref_t) ||
        h->sizes[3] != sizeof(ir_proto_def_t)) {
        munmap(base, len);
        return -1;
    }

    uint32_t want_crc = 0;
    memcpy(&want_crc, base + len - 4, 4);
    uint32_t got_crc = ir_tables_crc32(base, len - 4);
    if (got_crc != want_crc) {
        munmap(base, len);
        return -1;
    }

    size_t elem_sz[8] = {
        sizeof(int32_t), sizeof(ir_atom_slice_t), sizeof(ir_ir_seg_t), sizeof(ir_atom_slice_t),
        sizeof(ir_seg_ref_t), 1, 1, sizeof(ir_proto_def_t)
    };
    for (int i = 0; i < 8; i++) {
        size_t need = (size_t)h->counts[i] * elem_sz[i];
        if (h->offsets[i] < sizeof(*h) || (size_t)h->offsets[i] + need > len - 4) {
            munmap(base, len);
            return -1;
        }
    }

    out->atom_pool = (const int32_t *)(base + h->offsets[0]);
    out->atom_count = h->counts[0];
    out->bit_encs = (const ir_atom_slice_t *)(base + h->offsets[1]);
    out->bit_enc_count = h->counts[1];
    out->ir_segs = (const ir_ir_seg_t *)(base + h->offsets[2]);
    out->ir_seg_count = h->counts[2];
    out->code_segs = (const ir_atom_slice_t *)(base + h->offsets[3]);
    out->code_seg_count = h->counts[3];
    out->seg_refs = (const ir_seg_ref_t *)(base + h->offsets[4]);
    out->seg_ref_count = h->counts[4];
    out->seg_ids = (const char *)(base + h->offsets[5]);
    out->seg_ids_len = h->counts[5];
    out->proto_names = (const char *)(base + h->offsets[6]);
    out->proto_names_len = h->counts[6];
    out->protos = (const ir_proto_def_t *)(base + h->offsets[7]);
    out->proto_count = h->counts[7];
    return 0;
}

static pthread_once_t s_once = PTHREAD_ONCE_INIT;
static ir_tables_t s_mmap_tables;
static int s_mmap_ok = 0;

static void load_default_once(void) {
    const char *env_path = getenv("HARMONY_IR_TABLES_PATH");
    if (env_path && env_path[0] && ir_tables_mmap_open(env_path, &s_mmap_tables) == 0) {
        s_mmap_ok = 1;
        return;
    }
    if (ir_tables_mmap_open(IR_TABLES_MMAP_PATH_DEFAULT, &s_mmap_tables) == 0) {
        s_mmap_ok = 1;
        return;
    }
    if (ir_tables_mmap_open("/tmp/ir_protocols.bin", &s_mmap_tables) == 0) {
        s_mmap_ok = 1;
        return;
    }
    fprintf(stderr, "[-] IR protocol table not found at %s (run gen_ir_tables_bin / update bundle)\n",
            IR_TABLES_MMAP_PATH_DEFAULT);
}

const ir_tables_t *ir_tables_mmap_default(void) {
    pthread_once(&s_once, load_default_once);
    return s_mmap_ok ? &s_mmap_tables : &s_mmap_tables; /* empty zeroed struct if missing */
}
