/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room pure-C Vorbis I decoder supporting FMOD FSB5 mode=15
 * (VORBISDATA setup reconstruction + uint16_le framed packets) and standard
 * Ogg Vorbis streams ("OggS").
 */
#include "twd_vorbis.h"
#include "fsb_vorbis_headers.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define VORBIS_PI 3.14159265358979323846
#define VORBIS_FAST_BITS 10
#define VORBIS_FAST_SIZE (1 << VORBIS_FAST_BITS)
#define VORBIS_MAX_CH 2

/* --- Bitreader (LSB-first) --- */

typedef struct {
    const uint8_t *buf;
    size_t len;
    size_t pos;
    uint32_t acc;
    int avail;
    int eof;
} vbr_t;

static void vbr_init(vbr_t *b, const uint8_t *buf, size_t len) {
    b->buf = buf;
    b->len = len;
    b->pos = 0u;
    b->acc = 0u;
    b->avail = 0;
    b->eof = 0;
}

static void vbr_refill(vbr_t *b, int need) {
    while (b->avail < need && b->pos < b->len) {
        b->acc |= (uint32_t)b->buf[b->pos++] << b->avail;
        b->avail += 8;
    }
}

static uint32_t vbr_read(vbr_t *b, int n) {
    if (n <= 0) return 0u;
    if (n > 24) {
        uint32_t lo = vbr_read(b, 16);
        uint32_t hi = vbr_read(b, n - 16);
        return lo | (hi << 16);
    }
    vbr_refill(b, n);
    if (b->avail < n) {
        b->eof = 1;
        uint32_t rem = b->acc;
        b->acc = 0u;
        b->avail = 0;
        return rem;
    }
    uint32_t mask = (1u << n) - 1u;
    uint32_t val = b->acc & mask;
    b->acc >>= n;
    b->avail -= n;
    return val;
}

static uint32_t vbr_peek10(vbr_t *b, int *out_bits_avail) {
    vbr_refill(b, VORBIS_FAST_BITS);
    if (out_bits_avail) *out_bits_avail = b->avail;
    return b->acc & (VORBIS_FAST_SIZE - 1u);
}

static int vbr_ilog(uint32_t v) {
    int r = 0;
    while (v > 0u) {
        ++r;
        v >>= 1u;
    }
    return r;
}

static float vbr_float32_unpack(uint32_t x) {
    int32_t mant = (int32_t)(x & 0x1FFFFFu);
    uint32_t sign = x & 0x80000000u;
    int32_t exp = (int32_t)((x & 0x7FE00000u) >> 21u);
    if (sign) mant = -mant;
    return ldexpf((float)mant, exp - 788);
}

/* --- Codebooks --- */

typedef struct {
    int32_t left;
    int32_t right;
    int32_t sym;
    uint8_t full;
} vq_node_t;

typedef struct {
    uint32_t dim;
    uint32_t entries;
    int32_t fast[VORBIS_FAST_SIZE];
    vq_node_t *nodes;
    uint32_t num_nodes;
    uint32_t cap_nodes;
    int lookup_type;
    float q_min;
    float q_delta;
    int seq_p;
    uint32_t vals;
    uint32_t *mult;
    float *vq_flat; /* pre-expanded entries * dim when type 2 */
} vq_book_t;

static int32_t trie_alloc_node(vq_book_t *bk) {
    if (bk->num_nodes >= bk->cap_nodes) {
        uint32_t ncap = bk->cap_nodes ? bk->cap_nodes * 2u : 256u;
        vq_node_t *nn = (vq_node_t *)realloc(bk->nodes, (size_t)ncap * sizeof(vq_node_t));
        if (!nn) return -1;
        bk->nodes = nn;
        bk->cap_nodes = ncap;
    }
    int32_t id = (int32_t)bk->num_nodes++;
    bk->nodes[id].left = -1;
    bk->nodes[id].right = -1;
    bk->nodes[id].sym = -1;
    bk->nodes[id].full = 0u;
    return id;
}

static int trie_insert(vq_book_t *bk, int32_t node, int depth, int32_t sym) {
    if (node < 0 || bk->nodes[node].full) return -1;
    if (depth == 0) {
        if (bk->nodes[node].left >= 0 || bk->nodes[node].right >= 0 || bk->nodes[node].sym >= 0) {
            return -1;
        }
        bk->nodes[node].sym = sym;
        bk->nodes[node].full = 1u;
        return 0;
    }
    if (bk->nodes[node].sym >= 0) return -1;
    if (bk->nodes[node].left < 0) {
        int32_t c = trie_alloc_node(bk);
        if (c < 0) return -1;
        bk->nodes[node].left = c;
    }
    if (trie_insert(bk, bk->nodes[node].left, depth - 1, sym) == 0) {
        int32_t l = bk->nodes[node].left;
        int32_t r = bk->nodes[node].right;
        bk->nodes[node].full = (uint8_t)((l >= 0 && bk->nodes[l].full) && (r >= 0 && bk->nodes[r].full));
        return 0;
    }
    if (bk->nodes[node].right < 0) {
        int32_t c = trie_alloc_node(bk);
        if (c < 0) return -1;
        bk->nodes[node].right = c;
    }
    if (trie_insert(bk, bk->nodes[node].right, depth - 1, sym) == 0) {
        int32_t l = bk->nodes[node].left;
        int32_t r = bk->nodes[node].right;
        bk->nodes[node].full = (uint8_t)((l >= 0 && bk->nodes[l].full) && (r >= 0 && bk->nodes[r].full));
        return 0;
    }
    return -1;
}

static void trie_fill_fast(vq_book_t *bk, int32_t node, int depth, uint32_t lsb_code) {
    if (node < 0) return;
    if (bk->nodes[node].sym >= 0) {
        if (depth > 0 && depth <= VORBIS_FAST_BITS) {
            int32_t packed = (bk->nodes[node].sym << 5) | depth;
            uint32_t step = 1u << depth;
            for (uint32_t idx = lsb_code; idx < VORBIS_FAST_SIZE; idx += step) {
                bk->fast[idx] = packed;
            }
        }
        return;
    }
    if (depth >= VORBIS_FAST_BITS) return;
    if (bk->nodes[node].left >= 0) {
        trie_fill_fast(bk, bk->nodes[node].left, depth + 1, lsb_code);
    }
    if (bk->nodes[node].right >= 0) {
        trie_fill_fast(bk, bk->nodes[node].right, depth + 1, lsb_code | (1u << depth));
    }
}

static uint32_t lookup1_values(uint32_t entries, uint32_t dim) {
    if (dim == 0u || entries == 0u) return 0u;
    uint32_t r = (uint32_t)floor(pow((double)entries, 1.0 / (double)dim));
    for (;;) {
        uint64_t p = 1ULL;
        for (uint32_t d = 0u; d < dim; ++d) {
            p *= (uint64_t)(r + 1u);
            if (p > (uint64_t)entries) break;
        }
        if (p <= (uint64_t)entries) ++r; else break;
    }
    while (r > 0u) {
        uint64_t p = 1ULL;
        for (uint32_t d = 0u; d < dim; ++d) {
            p *= (uint64_t)r;
            if (p > (uint64_t)entries) break;
        }
        if (p <= (uint64_t)entries) break;
        --r;
    }
    return r;
}

static void codebook_free(vq_book_t *bk) {
    free(bk->nodes);
    free(bk->mult);
    free(bk->vq_flat);
    memset(bk, 0, sizeof(*bk));
}

static int codebook_parse(vbr_t *b, vq_book_t *bk) {
    memset(bk, 0, sizeof(*bk));
    for (int i = 0; i < VORBIS_FAST_SIZE; ++i) bk->fast[i] = -1;
    if (vbr_read(b, 24) != 0x564342u) return -1;
    bk->dim = vbr_read(b, 16);
    bk->entries = vbr_read(b, 24);
    if (bk->entries == 0u || bk->entries > 65536u || bk->dim > 256u) return -1;

    uint8_t *lens = (uint8_t *)calloc(bk->entries, sizeof(uint8_t));
    if (!lens) return -1;

    uint32_t ordered = vbr_read(b, 1);
    if (!ordered) {
        uint32_t sparse = vbr_read(b, 1);
        for (uint32_t i = 0u; i < bk->entries; ++i) {
            if (sparse) {
                if (vbr_read(b, 1)) lens[i] = (uint8_t)(vbr_read(b, 5) + 1u);
            } else {
                lens[i] = (uint8_t)(vbr_read(b, 5) + 1u);
            }
        }
    } else {
        uint32_t cur_len = vbr_read(b, 5) + 1u;
        uint32_t cur_entry = 0u;
        while (cur_entry < bk->entries) {
            int bits = vbr_ilog(bk->entries - cur_entry);
            uint32_t num = vbr_read(b, bits);
            if (cur_entry + num > bk->entries || cur_len > 32u) {
                free(lens);
                return -1;
            }
            for (uint32_t k = 0u; k < num; ++k) lens[cur_entry++] = (uint8_t)cur_len;
            ++cur_len;
        }
    }
    if (b->eof) {
        free(lens);
        return -1;
    }

    if (trie_alloc_node(bk) < 0) {
        free(lens);
        return -1;
    }
    for (uint32_t i = 0u; i < bk->entries; ++i) {
        if (lens[i] > 0u) {
            if (lens[i] > 32u || trie_insert(bk, 0, (int)lens[i], (int32_t)i) != 0) {
                free(lens);
                return -1;
            }
        }
    }
    free(lens);
    trie_fill_fast(bk, 0, 0, 0u);

    bk->lookup_type = (int)vbr_read(b, 4);
    if (bk->lookup_type == 1 || bk->lookup_type == 2) {
        bk->q_min = vbr_float32_unpack(vbr_read(b, 32));
        bk->q_delta = vbr_float32_unpack(vbr_read(b, 32));
        int q_bits = (int)vbr_read(b, 4) + 1;
        bk->seq_p = (int)vbr_read(b, 1);
        uint32_t count = 0u;
        if (bk->lookup_type == 1) {
            bk->vals = lookup1_values(bk->entries, bk->dim);
            count = bk->vals;
        } else {
            count = bk->entries * bk->dim;
        }
        if (count > 0u) {
            bk->mult = (uint32_t *)malloc((size_t)count * sizeof(uint32_t));
            if (!bk->mult) return -1;
            for (uint32_t i = 0u; i < count; ++i) {
                bk->mult[i] = vbr_read(b, q_bits);
            }
        }
        if (bk->lookup_type == 2 && bk->entries > 0u && bk->dim > 0u) {
            bk->vq_flat = (float *)malloc((size_t)bk->entries * (size_t)bk->dim * sizeof(float));
            if (!bk->vq_flat) return -1;
            for (uint32_t e = 0u; e < bk->entries; ++e) {
                float last = 0.0f;
                for (uint32_t j = 0u; j < bk->dim; ++j) {
                    size_t idx = (size_t)e * (size_t)bk->dim + (size_t)j;
                    float val = (float)bk->mult[idx] * bk->q_delta + bk->q_min + last;
                    if (bk->seq_p) last = val;
                    bk->vq_flat[idx] = val;
                }
            }
        }
    } else if (bk->lookup_type != 0) {
        return -1;
    }
    return b->eof ? -1 : 0;
}

static int32_t vq_decode(vbr_t *b, const vq_book_t *bk) {
    int avail = 0;
    uint32_t p = vbr_peek10(b, &avail);
    if (avail == 0) {
        b->eof = 1;
        return -1;
    }
    int32_t f = bk->fast[p];
    if (f >= 0) {
        int len = f & 31;
        if (len > b->avail) {
            b->eof = 1;
            return -1;
        }
        b->acc >>= len;
        b->avail -= len;
        return f >> 5;
    }
    int32_t node = 0;
    while (node >= 0 && bk->nodes[node].sym < 0) {
        uint32_t bit = vbr_read(b, 1);
        if (b->eof) return -1;
        node = bit ? bk->nodes[node].right : bk->nodes[node].left;
    }
    return (node >= 0) ? bk->nodes[node].sym : -1;
}

static void vq_decode_add(vbr_t *b, const vq_book_t *bk, float *dst, uint32_t stride, uint32_t count) {
    (void)count;
    int32_t sym = vq_decode(b, bk);
    if (sym < 0) return;
    if (bk->lookup_type == 1 && bk->vals > 0u) {
        float last = 0.0f;
        uint32_t div = 1u;
        uint32_t e = (uint32_t)sym;
        for (uint32_t j = 0u; j < bk->dim; ++j) {
            uint32_t off = (e / div) % bk->vals;
            float val = (float)bk->mult[off] * bk->q_delta + bk->q_min + last;
            if (bk->seq_p) last = val;
            dst[j * stride] += val;
            div *= bk->vals;
        }
    } else if (bk->lookup_type == 2 && bk->vq_flat) {
        const float *src = bk->vq_flat + (size_t)sym * (size_t)bk->dim;
        for (uint32_t j = 0u; j < bk->dim; ++j) {
            dst[j * stride] += src[j];
        }
    }
}

/* --- Floor 1 --- */

typedef struct {
    uint8_t partitions;
    uint8_t partition_class[32];
    uint8_t class_dim[16];
    uint8_t class_subclass[16];
    uint8_t class_masterbook[16];
    int16_t subclass_books[16][8];
    uint8_t multiplier;
    uint8_t values;
    int16_t x_list[65];
    uint8_t sort_idx[65];
    uint8_t low_nb[65];
    uint8_t high_nb[65];
} vfloor1_t;

static float g_floor1_fromdb[256];
static int g_floor1_db_init = 0;

static void init_floor1_db_table(void) {
    if (g_floor1_db_init) return;
    /* Vorbis I §9.2.3: 140/256 dB per step up to 0 dB */
    for (int i = 0; i < 256; ++i) {
        double db = ((double)(i - 255)) * (140.0 / 256.0);
        g_floor1_fromdb[i] = (float)pow(10.0, db / 20.0);
    }
    g_floor1_fromdb[255] = 1.0f;
    g_floor1_db_init = 1;
}

static int floor1_parse(vbr_t *b, vfloor1_t *fl, uint32_t num_books) {
    memset(fl, 0, sizeof(*fl));
    fl->partitions = (uint8_t)vbr_read(b, 5);
    int max_cls = -1;
    for (uint8_t i = 0u; i < fl->partitions; ++i) {
        fl->partition_class[i] = (uint8_t)vbr_read(b, 4);
        if ((int)fl->partition_class[i] > max_cls) max_cls = (int)fl->partition_class[i];
    }
    for (int c = 0; c <= max_cls; ++c) {
        fl->class_dim[c] = (uint8_t)(vbr_read(b, 3) + 1u);
        fl->class_subclass[c] = (uint8_t)vbr_read(b, 2);
        if (fl->class_subclass[c] > 0u) {
            fl->class_masterbook[c] = (uint8_t)vbr_read(b, 8);
            if (fl->class_masterbook[c] >= num_books) return -1;
        }
        uint32_t sc_cnt = 1u << fl->class_subclass[c];
        for (uint32_t s = 0u; s < sc_cnt; ++s) {
            int16_t sb = (int16_t)((int32_t)vbr_read(b, 8) - 1);
            if (sb >= (int16_t)num_books) return -1;
            fl->subclass_books[c][s] = sb;
        }
    }
    fl->multiplier = (uint8_t)(vbr_read(b, 2) + 1u);
    uint8_t rangebits = (uint8_t)vbr_read(b, 4);
    fl->x_list[0] = 0;
    fl->x_list[1] = (int16_t)(1u << rangebits);
    fl->values = 2u;
    for (uint8_t p = 0u; p < fl->partitions; ++p) {
        uint8_t c = fl->partition_class[p];
        for (uint8_t j = 0u; j < fl->class_dim[c]; ++j) {
            if (fl->values >= 65u) return -1;
            fl->x_list[fl->values++] = (int16_t)vbr_read(b, rangebits);
        }
    }
    for (uint8_t i = 0u; i < fl->values; ++i) fl->sort_idx[i] = i;
    for (uint8_t i = 0u; i < fl->values; ++i) {
        for (uint8_t j = (uint8_t)(i + 1u); j < fl->values; ++j) {
            if (fl->x_list[fl->sort_idx[j]] < fl->x_list[fl->sort_idx[i]]) {
                uint8_t tmp = fl->sort_idx[i];
                fl->sort_idx[i] = fl->sort_idx[j];
                fl->sort_idx[j] = tmp;
            }
        }
    }
    for (uint8_t i = 2u; i < fl->values; ++i) {
        int lo_i = 0, hi_i = 1;
        int16_t x = fl->x_list[i];
        int16_t best_lo = -1, best_hi = 32767;
        for (uint8_t j = 0u; j < i; ++j) {
            int16_t xj = fl->x_list[j];
            if (xj < x && xj > best_lo) { best_lo = xj; lo_i = (int)j; }
            if (xj > x && xj < best_hi) { best_hi = xj; hi_i = (int)j; }
        }
        fl->low_nb[i] = (uint8_t)lo_i;
        fl->high_nb[i] = (uint8_t)hi_i;
    }
    return b->eof ? -1 : 0;
}

static int render_point(int x0, int y0, int x1, int y1, int X) {
    int dy = y1 - y0;
    int adx = x1 - x0;
    int ady = (dy < 0) ? -dy : dy;
    int err = ady * (X - x0);
    int off = (adx > 0) ? (err / adx) : 0;
    return (dy < 0) ? (y0 - off) : (y0 + off);
}

static void render_line(int x0, int y0, int x1, int y1, float *d, int n) {
    int dy = y1 - y0;
    int adx = x1 - x0;
    int ady = (dy < 0) ? -dy : dy;
    int base = (adx > 0) ? (dy / adx) : 0;
    int y = y0;
    int err = 0;
    int sy = (dy < 0) ? (base - 1) : (base + 1);
    int abase = (base < 0) ? -base : base;
    ady -= abase * adx;
    if (x0 >= 0 && x0 < n) d[x0] *= g_floor1_fromdb[y & 255];
    for (int x = x0 + 1; x < x1; ++x) {
        err += ady;
        if (err >= adx) {
            err -= adx;
            y += sy;
        } else {
            y += base;
        }
        if (x >= 0 && x < n) d[x] *= g_floor1_fromdb[y & 255];
    }
}

static int floor1_decode_packet(vbr_t *b, const vfloor1_t *fl, const vq_book_t *books, int32_t *out_y) {
    if (!vbr_read(b, 1)) return 0; /* zero / silent channel */
    static const int k_range[4] = { 256, 128, 86, 64 };
    int range = k_range[fl->multiplier - 1u];
    int bits = vbr_ilog((uint32_t)(range - 1));
    out_y[0] = (int32_t)vbr_read(b, bits);
    out_y[1] = (int32_t)vbr_read(b, bits);
    int off = 2;
    for (uint8_t p = 0u; p < fl->partitions; ++p) {
        uint8_t c = fl->partition_class[p];
        uint8_t cdim = fl->class_dim[c];
        uint8_t cbits = fl->class_subclass[c];
        uint32_t csub = (1u << cbits) - 1u;
        int32_t cval = 0;
        if (cbits > 0u) {
            cval = vq_decode(b, &books[fl->class_masterbook[c]]);
            if (cval < 0) return 0;
        }
        for (uint8_t j = 0u; j < cdim; ++j) {
            int16_t sbook = fl->subclass_books[c][cval & (int32_t)csub];
            cval >>= cbits;
            if (sbook >= 0) {
                int32_t v = vq_decode(b, &books[sbook]);
                if (v < 0) return 0;
                out_y[off++] = v;
            } else {
                out_y[off++] = 0;
            }
        }
    }
    return b->eof ? 0 : 1;
}

static void floor1_synthesize(const vfloor1_t *fl, const int32_t *Y, float *out, int n) {
    static const int k_range[4] = { 256, 128, 86, 64 };
    int range = k_range[fl->multiplier - 1u];
    uint8_t step2[65];
    int32_t final_y[65];
    memset(step2, 0, sizeof(step2));
    step2[0] = 1u;
    step2[1] = 1u;
    final_y[0] = Y[0];
    final_y[1] = Y[1];

    for (uint8_t i = 2u; i < fl->values; ++i) {
        uint8_t lo = fl->low_nb[i];
        uint8_t hi = fl->high_nb[i];
        int pred = render_point(fl->x_list[lo], final_y[lo], fl->x_list[hi], final_y[hi], fl->x_list[i]);
        int val = Y[i];
        int highroom = range - pred;
        int lowroom = pred;
        int room = ((highroom < lowroom) ? highroom : lowroom) * 2;
        if (val != 0) {
            step2[lo] = 1u;
            step2[hi] = 1u;
            step2[i] = 1u;
            if (val >= room) {
                final_y[i] = (highroom > lowroom) ? (val - lowroom + pred) : (pred - val + highroom - 1);
            } else {
                final_y[i] = (val & 1) ? (pred - ((val + 1) >> 1)) : (pred + (val >> 1));
            }
        } else {
            step2[i] = 0u;
            final_y[i] = pred;
        }
    }

    int hx = 0;
    int lx = 0;
    int ly = final_y[0] * fl->multiplier;
    for (uint8_t k = 1u; k < fl->values; ++k) {
        uint8_t idx = fl->sort_idx[k];
        if (step2[idx]) {
            int hy = final_y[idx] * fl->multiplier;
            hx = fl->x_list[idx];
            render_line(lx, ly, hx, hy, out, n);
            lx = hx;
            ly = hy;
        }
    }
    if (hx < n) {
        float tail = g_floor1_fromdb[ly & 255];
        for (int j = hx; j < n; ++j) out[j] *= tail;
    }
}

/* --- Residue --- */

typedef struct {
    uint16_t type;
    uint32_t begin;
    uint32_t end;
    uint32_t partsize;
    uint8_t classifications;
    uint8_t classbook;
    uint8_t cascade[64];
    int16_t books[64][8];
} vresidue_t;

static int residue_parse(vbr_t *b, vresidue_t *rs, uint16_t type, uint32_t num_books) {
    memset(rs, 0, sizeof(*rs));
    rs->type = type;
    rs->begin = vbr_read(b, 24);
    rs->end = vbr_read(b, 24);
    rs->partsize = vbr_read(b, 24) + 1u;
    rs->classifications = (uint8_t)(vbr_read(b, 6) + 1u);
    rs->classbook = (uint8_t)vbr_read(b, 8);
    if (rs->classbook >= num_books || rs->classifications > 64u) return -1;
    for (uint8_t i = 0u; i < rs->classifications; ++i) {
        uint8_t low = (uint8_t)vbr_read(b, 3);
        uint8_t high = vbr_read(b, 1) ? (uint8_t)vbr_read(b, 5) : 0u;
        rs->cascade[i] = (uint8_t)((high << 3u) | low);
    }
    for (uint8_t i = 0u; i < rs->classifications; ++i) {
        for (int j = 0; j < 8; ++j) {
            if (rs->cascade[i] & (1u << j)) {
                int16_t bk = (int16_t)vbr_read(b, 8);
                if (bk >= (int16_t)num_books) return -1;
                rs->books[i][j] = bk;
            } else {
                rs->books[i][j] = -1;
            }
        }
    }
    return b->eof ? -1 : 0;
}

static void residue_decode(vbr_t *b,
                           const vresidue_t *rs,
                           const vq_book_t *books,
                           float **vecs,
                           int ch,
                           const int *do_not_decode,
                           int n2,
                           float *res2_scratch,
                           uint8_t *cls_buf,
                           size_t cls_buf_cap) {
    uint32_t limit = (rs->type == 2u) ? (uint32_t)(n2 * ch) : (uint32_t)n2;
    uint32_t actual_end = (rs->end < limit) ? rs->end : limit;
    if (actual_end <= rs->begin || rs->partsize == 0u) return;
    uint32_t n_to_read = actual_end - rs->begin;
    uint32_t part_read = n_to_read / rs->partsize;
    if (part_read == 0u) return;

    if (rs->type == 2u) {
        int any = 0;
        for (int c = 0; c < ch; ++c) if (!do_not_decode[c]) { any = 1; break; }
        if (!any) return;
        memset(res2_scratch, 0, (size_t)(n2 * ch) * sizeof(float));
    }

    const vq_book_t *cbook = &books[rs->classbook];
    uint32_t cdim = cbook->dim;
    if (cdim == 0u) return;
    uint32_t num_cw = (part_read + cdim - 1u) / cdim;
    uint32_t cls_stride = num_cw * cdim;
    size_t need_cls = (size_t)ch * (size_t)cls_stride;
    if (!cls_buf || need_cls > cls_buf_cap) return;
    memset(cls_buf, 0, need_cls);

    int res_ch = (rs->type == 2u) ? 1 : ch;
    for (int pass = 0; pass < 8; ++pass) {
        uint32_t pcount = 0u;
        uint32_t cw_idx = 0u;
        while (pcount < part_read) {
            if (pass == 0) {
                for (int c = 0; c < res_ch; ++c) {
                    if (rs->type != 2u && do_not_decode[c]) continue;
                    int32_t temp = vq_decode(b, cbook);
                    if (temp < 0 || b->eof) return;
                    for (int k = (int)cdim - 1; k >= 0; --k) {
                        uint32_t slot = cw_idx * cdim + (uint32_t)k;
                        cls_buf[(size_t)c * cls_stride + slot] = (uint8_t)((uint32_t)temp % rs->classifications);
                        temp /= (int32_t)rs->classifications;
                    }
                }
            }
            for (uint32_t i = 0u; i < cdim && pcount < part_read; ++i, ++pcount) {
                uint32_t offset = rs->begin + pcount * rs->partsize;
                for (int c = 0; c < res_ch; ++c) {
                    if (rs->type != 2u && do_not_decode[c]) continue;
                    uint8_t cls = cls_buf[(size_t)c * cls_stride + cw_idx * cdim + i];
                    int16_t vqbook_id = rs->books[cls][pass];
                    if (vqbook_id >= 0) {
                        const vq_book_t *vb = &books[vqbook_id];
                        if (vb->dim == 0u) continue;
                        if (rs->type == 0u) {
                            uint32_t step = rs->partsize / vb->dim;
                            for (uint32_t s = 0u; s < step; ++s) {
                                vq_decode_add(b, vb, vecs[c] + offset + s, step, rs->partsize);
                                if (b->eof) goto done_decode;
                            }
                        } else if (rs->type == 1u) {
                            for (uint32_t s = 0u; s < rs->partsize; s += vb->dim) {
                                vq_decode_add(b, vb, vecs[c] + offset + s, 1u, rs->partsize);
                                if (b->eof) goto done_decode;
                            }
                        } else {
                            for (uint32_t s = 0u; s < rs->partsize; s += vb->dim) {
                                vq_decode_add(b, vb, res2_scratch + offset + s, 1u, rs->partsize);
                                if (b->eof) goto done_decode;
                            }
                        }
                    }
                }
            }
            ++cw_idx;
        }
    }

done_decode:
    if (rs->type == 2u) {
        /* Deinterleave coupled residue 2 buffer back into channel vectors */
        uint32_t end_lim = (actual_end < (uint32_t)(n2 * ch)) ? actual_end : (uint32_t)(n2 * ch);
        for (uint32_t v = rs->begin; v < end_lim; ++v) {
            int c = (int)(v % (uint32_t)ch);
            uint32_t idx = v / (uint32_t)ch;
            if (!do_not_decode[c]) vecs[c][idx] += res2_scratch[v];
        }
    }
}

/* --- Mapping & Mode --- */

typedef struct {
    uint8_t submaps;
    uint16_t coupling_steps;
    uint8_t coupling_mag[256];
    uint8_t coupling_ang[256];
    uint8_t mux[VORBIS_MAX_CH];
    uint8_t submap_floor[16];
    uint8_t submap_res[16];
} vmapping_t;

typedef struct {
    uint8_t blockflag;
    uint8_t mapping;
} vmode_t;

/* --- FFT & IMDCT (precomputed plans -> zero trig in packet loop) --- */

typedef struct {
    int n;
    float *cos_a[2];
    float *sin_a[2];
    float *cos_b;
    float *sin_b;
    int *bitrev;
} imdct_plan_t;

static void imdct_plan_free(imdct_plan_t *pl) {
    free(pl->cos_a[0]);
    free(pl->cos_a[1]);
    free(pl->sin_a[0]);
    free(pl->sin_a[1]);
    free(pl->cos_b);
    free(pl->sin_b);
    free(pl->bitrev);
    memset(pl, 0, sizeof(*pl));
}

static int imdct_plan_init(imdct_plan_t *pl, int N) {
    memset(pl, 0, sizeof(*pl));
    pl->n = N;
    int n2 = N >> 1, n4 = N >> 2;
    pl->cos_b = (float *)malloc((size_t)n2 * sizeof(float));
    pl->sin_b = (float *)malloc((size_t)n2 * sizeof(float));
    pl->bitrev = (int *)malloc((size_t)n2 * sizeof(int));
    if (!pl->cos_b || !pl->sin_b || !pl->bitrev) {
        imdct_plan_free(pl);
        return -1;
    }
    for (int p = 0; p < 2; ++p) {
        pl->cos_a[p] = (float *)malloc((size_t)n2 * sizeof(float));
        pl->sin_a[p] = (float *)malloc((size_t)n2 * sizeof(float));
        if (!pl->cos_a[p] || !pl->sin_a[p]) {
            imdct_plan_free(pl);
            return -1;
        }
        for (int k = 0; k < n2; ++k) {
            double a = (2.0 * VORBIS_PI / (double)N) * ((double)(p + n4) + 0.5) * ((double)k + 0.5);
            pl->cos_a[p][k] = (float)cos(a);
            pl->sin_a[p][k] = (float)sin(a);
        }
    }
    for (int t = 0; t < n2; ++t) {
        double b = (2.0 * VORBIS_PI / (double)N) * (double)t;
        pl->cos_b[t] = (float)cos(b);
        pl->sin_b[t] = (float)sin(b);
    }
    int bits = 0;
    while ((1 << bits) < n2) ++bits;
    for (int i = 0; i < n2; ++i) {
        int r = 0, v = i;
        for (int b = 0; b < bits; ++b) {
            r = (r << 1) | (v & 1);
            v >>= 1;
        }
        pl->bitrev[i] = r;
    }
    return 0;
}

static void fft_radix2(float *re, float *im, int n, const int *bitrev) {
    for (int i = 0; i < n; ++i) {
        int j = bitrev[i];
        if (i < j) {
            float tr = re[i]; re[i] = re[j]; re[j] = tr;
            float ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
    }
    const double pi2 = 2.0 * VORBIS_PI;
    for (int len = 2; len <= n; len <<= 1) {
        double ang = -pi2 / (double)len;
        float wlen_r = (float)cos(ang), wlen_i = (float)sin(ang);
        for (int i = 0; i < n; i += len) {
            float wr = 1.0f, wi = 0.0f;
            int half = len >> 1;
            for (int j = 0; j < half; ++j) {
                int u = i + j, v = u + half;
                float tr = re[v] * wr - im[v] * wi;
                float ti = re[v] * wi + im[v] * wr;
                re[v] = re[u] - tr; im[v] = im[u] - ti;
                re[u] += tr; im[u] += ti;
                float nwr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = nwr;
            }
        }
    }
}

static void vorbis_imdct(const imdct_plan_t *pl, const float *X, float *y, float *re, float *im) {
    int N = pl->n, n2 = N >> 1;
    for (int p = 0; p < 2; ++p) {
        const float *ca = pl->cos_a[p];
        const float *sa = pl->sin_a[p];
        for (int k = 0; k < n2; ++k) {
            float xk = X[k];
            re[k] = xk * ca[k];
            im[k] = -xk * sa[k];
        }
        fft_radix2(re, im, n2, pl->bitrev);
        for (int t = 0; t < n2; ++t) {
            y[2 * t + p] = re[t] * pl->cos_b[t] + im[t] * pl->sin_b[t];
        }
    }
}

/* --- Decoder State --- */

typedef struct {
    uint32_t channels;
    uint32_t sample_rate;
    int bs0;
    int bs1;
    uint32_t num_books;
    vq_book_t *books;
    uint32_t num_floors;
    vfloor1_t floors[64];
    uint32_t num_res;
    vresidue_t residues[64];
    uint32_t num_maps;
    vmapping_t mappings[64];
    uint32_t num_modes;
    vmode_t modes[64];
    float *win0;
    float *win1;
    imdct_plan_t plan0;
    imdct_plan_t plan1;
    float *prev_out[VORBIS_MAX_CH];
    float *spec[VORBIS_MAX_CH];
    float *res_scratch;
    uint8_t *cls_scratch;
    size_t cls_scratch_cap;
    float *imdct_out;
    float *fft_re;
    float *fft_im;
    int has_prev;
    int prev_flag;
} vorbis_state_t;

static void vorbis_state_free(vorbis_state_t *st) {
    if (st->books) {
        for (uint32_t i = 0u; i < st->num_books; ++i) codebook_free(&st->books[i]);
        free(st->books);
    }
    imdct_plan_free(&st->plan0);
    imdct_plan_free(&st->plan1);
    free(st->win0);
    free(st->win1);
    for (uint32_t c = 0u; c < VORBIS_MAX_CH; ++c) {
        free(st->prev_out[c]);
        free(st->spec[c]);
    }
    free(st->res_scratch);
    free(st->cls_scratch);
    free(st->imdct_out);
    free(st->fft_re);
    free(st->fft_im);
    memset(st, 0, sizeof(*st));
}

static void build_window(float *w, int n) {
    int n2 = n >> 1;
    for (int i = 0; i < n2; ++i) {
        double s = sin(VORBIS_PI * ((double)i + 0.5) / (double)n);
        w[i] = (float)sin(0.5 * VORBIS_PI * s * s);
    }
}

static int vorbis_parse_id(vorbis_state_t *st, const uint8_t *pkt, size_t len) {
    if (!pkt || len < 30u || pkt[0] != 0x01u || memcmp(pkt + 1u, "vorbis", 6u) != 0) return -1;
    vbr_t b;
    vbr_init(&b, pkt + 7u, len - 7u);
    uint32_t ver = vbr_read(&b, 32);
    st->channels = vbr_read(&b, 8);
    st->sample_rate = vbr_read(&b, 32);
    (void)vbr_read(&b, 32);
    (void)vbr_read(&b, 32);
    (void)vbr_read(&b, 32);
    uint32_t exp0 = vbr_read(&b, 4);
    uint32_t exp1 = vbr_read(&b, 4);
    uint32_t framing = vbr_read(&b, 1);
    if (ver != 0u || st->channels == 0u || st->channels > VORBIS_MAX_CH || st->sample_rate == 0u || !framing) {
        return -1;
    }
    if (exp0 < 6u || exp0 > 13u || exp1 < exp0 || exp1 > 13u) return -1;
    st->bs0 = 1 << exp0;
    st->bs1 = 1 << exp1;
    return 0;
}

static int vorbis_parse_setup(vorbis_state_t *st, const uint8_t *pkt, size_t len) {
    init_floor1_db_table();
    if (!pkt || len < 8u || pkt[0] != 0x05u || memcmp(pkt + 1u, "vorbis", 6u) != 0) return -1;
    vbr_t b;
    vbr_init(&b, pkt + 7u, len - 7u);

    st->num_books = vbr_read(&b, 8) + 1u;
    st->books = (vq_book_t *)calloc(st->num_books, sizeof(vq_book_t));
    if (!st->books) return -1;
    for (uint32_t i = 0u; i < st->num_books; ++i) {
        if (codebook_parse(&b, &st->books[i]) != 0) return -1;
    }

    uint32_t time_cnt = vbr_read(&b, 6) + 1u;
    for (uint32_t i = 0u; i < time_cnt; ++i) {
        if (vbr_read(&b, 16) != 0u) return -1;
    }

    st->num_floors = vbr_read(&b, 6) + 1u;
    for (uint32_t i = 0u; i < st->num_floors; ++i) {
        uint32_t ft = vbr_read(&b, 16);
        if (ft != 1u || floor1_parse(&b, &st->floors[i], st->num_books) != 0) return -1;
    }

    st->num_res = vbr_read(&b, 6) + 1u;
    for (uint32_t i = 0u; i < st->num_res; ++i) {
        uint32_t rt = vbr_read(&b, 16);
        if (rt > 2u || residue_parse(&b, &st->residues[i], (uint16_t)rt, st->num_books) != 0) return -1;
    }

    st->num_maps = vbr_read(&b, 6) + 1u;
    for (uint32_t i = 0u; i < st->num_maps; ++i) {
        uint32_t mt = vbr_read(&b, 16);
        if (mt != 0u) return -1;
        vmapping_t *mp = &st->mappings[i];
        memset(mp, 0, sizeof(*mp));
        mp->submaps = vbr_read(&b, 1) ? (uint8_t)(vbr_read(&b, 4) + 1u) : 1u;
        if (vbr_read(&b, 1)) {
            mp->coupling_steps = (uint16_t)(vbr_read(&b, 8) + 1u);
            int cbits = vbr_ilog(st->channels - 1u);
            for (uint16_t s = 0u; s < mp->coupling_steps; ++s) {
                mp->coupling_mag[s] = (uint8_t)vbr_read(&b, cbits);
                mp->coupling_ang[s] = (uint8_t)vbr_read(&b, cbits);
                if (mp->coupling_mag[s] >= st->channels || mp->coupling_ang[s] >= st->channels) return -1;
            }
        }
        if (vbr_read(&b, 2) != 0u) return -1;
        if (mp->submaps > 1u) {
            for (uint32_t c = 0u; c < st->channels; ++c) {
                mp->mux[c] = (uint8_t)vbr_read(&b, 4);
                if (mp->mux[c] >= mp->submaps) return -1;
            }
        }
        for (uint8_t s = 0u; s < mp->submaps; ++s) {
            (void)vbr_read(&b, 8); /* time */
            mp->submap_floor[s] = (uint8_t)vbr_read(&b, 8);
            mp->submap_res[s] = (uint8_t)vbr_read(&b, 8);
            if (mp->submap_floor[s] >= st->num_floors || mp->submap_res[s] >= st->num_res) return -1;
        }
    }

    st->num_modes = vbr_read(&b, 6) + 1u;
    for (uint32_t i = 0u; i < st->num_modes; ++i) {
        st->modes[i].blockflag = (uint8_t)vbr_read(&b, 1);
        uint32_t wt = vbr_read(&b, 16);
        uint32_t tt = vbr_read(&b, 16);
        st->modes[i].mapping = (uint8_t)vbr_read(&b, 8);
        if (wt != 0u || tt != 0u || st->modes[i].mapping >= st->num_maps) return -1;
    }
    if (vbr_read(&b, 1) != 1u) return -1;

    st->win0 = (float *)malloc((size_t)(st->bs0 >> 1) * sizeof(float));
    st->win1 = (float *)malloc((size_t)(st->bs1 >> 1) * sizeof(float));
    st->res_scratch = (float *)malloc((size_t)st->bs1 * (size_t)st->channels * sizeof(float));
    st->cls_scratch_cap = (size_t)st->bs1 * (size_t)st->channels + 256u;
    st->cls_scratch = (uint8_t *)malloc(st->cls_scratch_cap);
    st->imdct_out = (float *)malloc((size_t)st->bs1 * sizeof(float));
    st->fft_re = (float *)malloc((size_t)st->bs1 * sizeof(float));
    st->fft_im = (float *)malloc((size_t)st->bs1 * sizeof(float));
    if (!st->win0 || !st->win1 || !st->res_scratch || !st->cls_scratch ||
        !st->imdct_out || !st->fft_re || !st->fft_im ||
        imdct_plan_init(&st->plan0, st->bs0) != 0 ||
        imdct_plan_init(&st->plan1, st->bs1) != 0) {
        return -1;
    }
    for (uint32_t c = 0u; c < st->channels; ++c) {
        st->prev_out[c] = (float *)calloc((size_t)st->bs1, sizeof(float));
        st->spec[c] = (float *)calloc((size_t)st->bs1, sizeof(float));
        if (!st->prev_out[c] || !st->spec[c]) return -1;
    }
    build_window(st->win0, st->bs0);
    build_window(st->win1, st->bs1);
    return 0;
}

static int16_t clamp_i16(float v) {
    int32_t s = (int32_t)lrintf(v * 32767.0f);
    if (s > 32767) return 32767;
    if (s < -32768) return -32768;
    return (int16_t)s;
}

typedef struct {
    int16_t *pcm;
    uint32_t frames;
    uint32_t cap_frames;
    uint32_t channels;
} pcm_accum_t;

static int pcm_accum_push(pcm_accum_t *pa, uint32_t nframes) {
    if (pa->frames + nframes > pa->cap_frames) {
        uint32_t ncap = pa->cap_frames ? pa->cap_frames * 2u : 4096u;
        while (ncap < pa->frames + nframes) ncap *= 2u;
        int16_t *nb = (int16_t *)realloc(pa->pcm, (size_t)ncap * (size_t)pa->channels * sizeof(int16_t));
        if (!nb) return -1;
        pa->pcm = nb;
        pa->cap_frames = ncap;
    }
    return 0;
}

static int vorbis_decode_audio_packet(vorbis_state_t *st, const uint8_t *pkt, size_t len, pcm_accum_t *pa) {
    if (!pkt || len == 0u) return 0;
    vbr_t b;
    vbr_init(&b, pkt, len);
    if (vbr_read(&b, 1) != 0u) return 0; /* non-audio packet */
    int mbits = vbr_ilog(st->num_modes - 1u);
    uint32_t mode_idx = vbr_read(&b, mbits);
    if (b.eof || mode_idx >= st->num_modes) return -1;

    int cur_flag = (int)st->modes[mode_idx].blockflag;
    int n = cur_flag ? st->bs1 : st->bs0;
    int n2 = n >> 1;
    int prev_w = 0, next_w = 0;
    if (cur_flag) {
        prev_w = (int)vbr_read(&b, 1);
        next_w = (int)vbr_read(&b, 1);
        (void)prev_w;
        (void)next_w;
    }

    const vmapping_t *mp = &st->mappings[st->modes[mode_idx].mapping];
    int32_t floor_y[VORBIS_MAX_CH][65];
    int floor_nz[VORBIS_MAX_CH];
    int no_res[VORBIS_MAX_CH];
    for (uint32_t c = 0u; c < st->channels; ++c) {
        uint8_t sub = mp->mux[c];
        uint8_t fl_id = mp->submap_floor[sub];
        int nz = floor1_decode_packet(&b, &st->floors[fl_id], st->books, floor_y[c]);
        floor_nz[c] = nz;
        no_res[c] = nz ? 0 : 1;
        memset(st->spec[c], 0, (size_t)n2 * sizeof(float));
    }

    /* Per Vorbis I §4.3.2, coupled pairs both carry residue if either floor is non-zero */
    for (uint16_t cs = 0u; cs < mp->coupling_steps; ++cs) {
        if (!no_res[mp->coupling_mag[cs]] || !no_res[mp->coupling_ang[cs]]) {
            no_res[mp->coupling_mag[cs]] = 0;
            no_res[mp->coupling_ang[cs]] = 0;
        }
    }

    for (uint8_t s = 0u; s < mp->submaps; ++s) {
        float *sub_vecs[VORBIS_MAX_CH];
        int sub_dnd[VORBIS_MAX_CH];
        int ch_in_sub = 0;
        for (uint32_t c = 0u; c < st->channels; ++c) {
            if (mp->mux[c] == s) {
                sub_vecs[ch_in_sub] = st->spec[c];
                sub_dnd[ch_in_sub] = no_res[c];
                ++ch_in_sub;
            }
        }
        if (ch_in_sub > 0) {
            residue_decode(&b, &st->residues[mp->submap_res[s]], st->books,
                           sub_vecs, ch_in_sub, sub_dnd, n2, st->res_scratch,
                           st->cls_scratch, st->cls_scratch_cap);
        }
    }

    /* Inverse coupling (reverse order) */
    for (int cs = (int)mp->coupling_steps - 1; cs >= 0; --cs) {
        float *mag = st->spec[mp->coupling_mag[cs]];
        float *ang = st->spec[mp->coupling_ang[cs]];
        for (int i = 0; i < n2; ++i) {
            float m = mag[i], a = ang[i];
            if (m > 0.0f) {
                if (a > 0.0f) { mag[i] = m; ang[i] = m - a; }
                else          { ang[i] = m; mag[i] = m + a; }
            } else {
                if (a > 0.0f) { mag[i] = m; ang[i] = m + a; }
                else          { ang[i] = m; mag[i] = m - a; }
            }
        }
    }

    /* Dot with Floor 1 & IMDCT (using floor_nz so silent channels stay silent) */
    for (uint32_t c = 0u; c < st->channels; ++c) {
        if (!floor_nz[c]) {
            memset(st->imdct_out, 0, (size_t)n * sizeof(float));
        } else {
            uint8_t sub = mp->mux[c];
            floor1_synthesize(&st->floors[mp->submap_floor[sub]], floor_y[c], st->spec[c], n2);
            vorbis_imdct(cur_flag ? &st->plan1 : &st->plan0, st->spec[c], st->imdct_out, st->fft_re, st->fft_im);
        }
        /* Window right half for storage -> prev_out overlap handled below using full cur buffer */
        /* Store unwindowed IMDCT? Actually apply left slope now and copy right half unwindowed?
           Easier: copy IMDCT[0..n-1] -> wait: prev_out only needs n/2? Keep full IMDCT[0..n-1] per channel! */
        memcpy(st->spec[c], st->imdct_out, (size_t)n * sizeof(float));
    }

    /* Window each channel's IMDCT buffer cleanly per Vorbis I §4.3.1 */
    const float *w_short = st->win0;
    const float *w_long = st->win1;
    int left_start = (cur_flag && st->has_prev && !st->prev_flag) ? ((n >> 2) - (st->bs0 >> 2)) : 0;
    int left_len = (cur_flag && st->has_prev && !st->prev_flag) ? (st->bs0 >> 1) : (n >> 1);
    const float *lw = (cur_flag && st->has_prev && !st->prev_flag) ? w_short : (cur_flag ? w_long : w_short);

    for (uint32_t c = 0u; c < st->channels; ++c) {
        float *buf = st->spec[c];
        for (int i = 0; i < left_start; ++i) buf[i] = 0.0f;
        for (int i = 0; i < left_len; ++i) buf[left_start + i] *= lw[i];
    }

    if (st->has_prev) {
        int prev_n = st->prev_flag ? st->bs1 : st->bs0;
        int out_frames = (prev_n + n) >> 2;
        if (pcm_accum_push(pa, (uint32_t)out_frames) != 0) return -1;

        for (uint32_t c = 0u; c < st->channels; ++c) {
            float *prev = st->prev_out[c];
            float *cur = st->spec[c];
            int p_half = prev_n >> 1;
            int out_idx = 0;

            if (prev_n == n) {
                const float *rw = cur_flag ? w_long : w_short;
                for (int i = 0; i < p_half; ++i) {
                    float v = prev[p_half + i] * rw[p_half - 1 - i] + cur[i];
                    pa->pcm[(size_t)(pa->frames + (uint32_t)out_idx) * st->channels + c] = clamp_i16(v);
                    ++out_idx;
                }
            } else if (prev_n < n) {
                /* Short prev -> Long cur */
                int lead_overlap = p_half;
                int mid_flat = (n >> 2) - (prev_n >> 2);
                for (int i = 0; i < lead_overlap; ++i) {
                    float v = prev[p_half + i] * w_short[p_half - 1 - i] + cur[mid_flat + i];
                    pa->pcm[(size_t)(pa->frames + (uint32_t)out_idx) * st->channels + c] = clamp_i16(v);
                    ++out_idx;
                }
                for (int i = 0; i < mid_flat; ++i) {
                    float v = cur[mid_flat + lead_overlap + i];
                    pa->pcm[(size_t)(pa->frames + (uint32_t)out_idx) * st->channels + c] = clamp_i16(v);
                    ++out_idx;
                }
            } else {
                /* Long prev -> Short cur */
                int lead_flat = (prev_n >> 2) - (n >> 2);
                int ov = n >> 1;
                for (int i = 0; i < lead_flat; ++i) {
                    float v = prev[p_half + i];
                    pa->pcm[(size_t)(pa->frames + (uint32_t)out_idx) * st->channels + c] = clamp_i16(v);
                    ++out_idx;
                }
                for (int i = 0; i < ov; ++i) {
                    float v = prev[p_half + lead_flat + i] * w_short[ov - 1 - i] + cur[i];
                    pa->pcm[(size_t)(pa->frames + (uint32_t)out_idx) * st->channels + c] = clamp_i16(v);
                    ++out_idx;
                }
            }
        }
        pa->frames += (uint32_t)out_frames;
    }

    for (uint32_t c = 0u; c < st->channels; ++c) {
        memcpy(st->prev_out[c], st->spec[c], (size_t)n * sizeof(float));
    }
    st->has_prev = 1;
    st->prev_flag = cur_flag;
    return 0;
}

/* --- Public Entrypoints --- */

int twd_vorbis_decode_fsb5(const uint8_t *payload,
                           size_t payload_size,
                           uint32_t channels,
                           uint32_t sample_rate,
                           uint32_t setup_crc32,
                           uint64_t expected_frames,
                           int16_t **out_pcm,
                           uint32_t *out_frames) {
    if (!payload || payload_size < 2u || !out_pcm || !out_frames) return -1;
    *out_pcm = NULL;
    *out_frames = 0u;

    size_t setup_len = 0u;
    const uint8_t *setup_pkt = twd_fsb_vorbis_find_setup(setup_crc32, &setup_len);
    if (!setup_pkt || setup_len < 8u) return -1;

    uint8_t id_pkt[30];
    memset(id_pkt, 0, sizeof(id_pkt));
    id_pkt[0] = 0x01u;
    memcpy(id_pkt + 1u, "vorbis", 6u);
    id_pkt[11] = (uint8_t)channels;
    id_pkt[12] = (uint8_t)(sample_rate & 0xFFu);
    id_pkt[13] = (uint8_t)((sample_rate >> 8u) & 0xFFu);
    id_pkt[14] = (uint8_t)((sample_rate >> 16u) & 0xFFu);
    id_pkt[15] = (uint8_t)((sample_rate >> 24u) & 0xFFu);
    id_pkt[28] = 0xB8u; /* blocksize_0 = 256 (8), blocksize_1 = 2048 (11) */
    id_pkt[29] = 0x01u;

    vorbis_state_t st;
    memset(&st, 0, sizeof(st));
    if (vorbis_parse_id(&st, id_pkt, sizeof(id_pkt)) != 0 ||
        vorbis_parse_setup(&st, setup_pkt, setup_len) != 0) {
        vorbis_state_free(&st);
        return -1;
    }

    pcm_accum_t pa;
    memset(&pa, 0, sizeof(pa));
    pa.channels = st.channels;
    if (expected_frames > 0ULL && expected_frames < 0x10000000ULL) {
        pa.cap_frames = (uint32_t)expected_frames + 4096u;
        pa.pcm = (int16_t *)malloc((size_t)pa.cap_frames * (size_t)pa.channels * sizeof(int16_t));
    }

    size_t pos = 0u;
    while (pos + 2u <= payload_size) {
        uint16_t pkt_sz = (uint16_t)payload[pos] | (uint16_t)((uint16_t)payload[pos + 1u] << 8u);
        pos += 2u;
        if (pkt_sz == 0u || pkt_sz == 0xFFFFu || pos + (size_t)pkt_sz > payload_size) break;
        if (vorbis_decode_audio_packet(&st, payload + pos, (size_t)pkt_sz, &pa) != 0) break;
        pos += (size_t)pkt_sz;
    }

    vorbis_state_free(&st);
    if (pa.frames == 0u || !pa.pcm) {
        free(pa.pcm);
        return -1;
    }
    if (expected_frames > 0ULL && expected_frames < (uint64_t)pa.frames) {
        pa.frames = (uint32_t)expected_frames;
    }
    *out_pcm = pa.pcm;
    *out_frames = pa.frames;
    return 0;
}

int twd_vorbis_decode_ogg(const uint8_t *data,
                          size_t data_size,
                          int16_t **out_pcm,
                          uint32_t *out_frames,
                          uint32_t *out_channels,
                          uint32_t *out_sample_rate) {
    if (!data || data_size < 28u || !out_pcm || !out_frames) return -1;
    *out_pcm = NULL;
    *out_frames = 0u;

    /* Walk Ogg pages and reassemble laced Vorbis packets */
    uint8_t *pkt_buf = NULL;
    size_t pkt_len = 0u, pkt_cap = 0u;
    int pkt_index = 0;
    vorbis_state_t st;
    memset(&st, 0, sizeof(st));
    int st_ready = 0;
    pcm_accum_t pa;
    memset(&pa, 0, sizeof(pa));

    size_t pos = 0u;
    while (pos + 27u <= data_size) {
        if (memcmp(data + pos, "OggS", 4u) != 0) break;
        uint8_t nseg = data[pos + 26u];
        if (pos + 27u + (size_t)nseg > data_size) break;
        const uint8_t *seg = data + pos + 27u;
        size_t body = pos + 27u + (size_t)nseg;
        size_t pay_off = body;
        for (uint8_t i = 0u; i < nseg; ++i) {
            uint8_t l = seg[i];
            if (pay_off + (size_t)l > data_size) goto done_ogg;
            if (pkt_len + (size_t)l > pkt_cap) {
                size_t ncap = pkt_cap ? pkt_cap * 2u : 4096u;
                while (ncap < pkt_len + (size_t)l) ncap *= 2u;
                uint8_t *nb = (uint8_t *)realloc(pkt_buf, ncap);
                if (!nb) goto fail_ogg;
                pkt_buf = nb;
                pkt_cap = ncap;
            }
            if (l > 0u) {
                memcpy(pkt_buf + pkt_len, data + pay_off, l);
                pkt_len += (size_t)l;
                pay_off += (size_t)l;
            }
            if (l < 255u) {
                /* Complete packet */
                if (pkt_index == 0) {
                    if (vorbis_parse_id(&st, pkt_buf, pkt_len) != 0) goto fail_ogg;
                    pa.channels = st.channels;
                } else if (pkt_index == 1) {
                    /* Comment packet */
                } else if (pkt_index == 2) {
                    if (vorbis_parse_setup(&st, pkt_buf, pkt_len) != 0) goto fail_ogg;
                    st_ready = 1;
                } else if (st_ready) {
                    if (vorbis_decode_audio_packet(&st, pkt_buf, pkt_len, &pa) != 0) goto done_ogg;
                }
                ++pkt_index;
                pkt_len = 0u;
            }
        }
        pos = pay_off;
    }

done_ogg:
    free(pkt_buf);
    if (!st_ready || pa.frames == 0u || !pa.pcm) {
        vorbis_state_free(&st);
        free(pa.pcm);
        return -1;
    }
    if (out_channels) *out_channels = st.channels;
    if (out_sample_rate) *out_sample_rate = st.sample_rate;
    vorbis_state_free(&st);
    *out_pcm = pa.pcm;
    *out_frames = pa.frames;
    return 0;

fail_ogg:
    free(pkt_buf);
    vorbis_state_free(&st);
    free(pa.pcm);
    return -1;
}
