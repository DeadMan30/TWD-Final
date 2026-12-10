/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_runtime.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t sc_rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static uint64_t sc_rd_u64(const uint8_t *p) {
    return (uint64_t)sc_rd_u32(p) | ((uint64_t)sc_rd_u32(p + 4u) << 32u);
}

static float sc_rd_f32(const uint8_t *p) {
    uint32_t v = sc_rd_u32(p);
    float f = 0.0f;
    memcpy(&f, &v, sizeof(f));
    return f;
}

static void sc_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
}

static int sc_str_eq_nocase(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        ++a;
        ++b;
    }
    return (*a == '\0' && *b == '\0');
}

static int sc_read_block(const uint8_t *buf, size_t limit, size_t *cursor,
                         size_t *out_start, size_t *out_end) {
    if (*cursor + 4u > limit) return -1;
    uint32_t blk_sz = sc_rd_u32(buf + *cursor);
    *cursor += 4u;
    if (blk_sz < 4u) return -1;
    size_t pay = (size_t)(blk_sz - 4u);
    if (pay > limit - *cursor) return -1;
    if (out_start) *out_start = *cursor;
    if (out_end) *out_end = *cursor + pay;
    *cursor += pay;
    return 0;
}

static void sc_read_meta_string(const uint8_t *bs_ptr, size_t bs_len, char *dst, size_t cap) {
    if (!dst || cap == 0u) return;
    dst[0] = '\0';
    if (!bs_ptr || bs_len < 4u) return;
    uint32_t slen = sc_rd_u32(bs_ptr);
    size_t avail = bs_len - 4u;
    size_t cp = ((size_t)slen <= avail) ? (size_t)slen : avail;
    if (cp >= cap) cp = cap - 1u;
    if (cp > 0u) memcpy(dst, bs_ptr + 4u, cp);
    dst[cp] = '\0';
}

static void sc_populate_agent_fields(twd_scene_agent_t *ag) {
    ag->scale[0] = 1.0f;
    ag->scale[1] = 1.0f;
    ag->scale[2] = 1.0f;
    ag->rot[0] = 0.0f;
    ag->rot[1] = 0.0f;
    ag->rot[2] = 0.0f;
    ag->rot[3] = 1.0f;
    ag->has_rot = 0;
    ag->visible = twd_propset_get_bool(&ag->props, "Visible", 1);
    const twd_prop_entry_t *rv = twd_propset_find(&ag->props, "Runtime: Visible");
    if (rv && rv->kind == TWD_PROP_BOOL) {
        ag->visible = rv->val.b ? 1 : 0;
    }

    (void)twd_propset_get_vec3(&ag->props, "Agent Position", ag->pos);
    const twd_prop_entry_t *arot = twd_propset_find(&ag->props, "Agent Rotation");
    if (!arot) arot = twd_propset_find(&ag->props, "Quaternion");
    if (arot && arot->kind == TWD_PROP_VEC4) {
        float qn = arot->val.vec[0] * arot->val.vec[0] + arot->val.vec[1] * arot->val.vec[1] +
                   arot->val.vec[2] * arot->val.vec[2] + arot->val.vec[3] * arot->val.vec[3];
        if (qn > 1e-6f) {
            memcpy(ag->rot, arot->val.vec, sizeof(ag->rot));
            ag->has_rot = 1;
        }
    }
    const twd_prop_entry_t *att = twd_propset_find_crc(&ag->props, 0xcdab21b527f20135ULL);
    if (att) {
        if (att->kind == TWD_PROP_STR && att->val.str && att->val.str[0] != '\0') {
            sc_copy_str(ag->parent_name, sizeof(ag->parent_name), att->val.str);
        }
        ag->pos[0] = att->aux_vec[0];
        ag->pos[1] = att->aux_vec[1];
        ag->pos[2] = att->aux_vec[2];
        float qn = att->aux_quat[0] * att->aux_quat[0] + att->aux_quat[1] * att->aux_quat[1] +
                   att->aux_quat[2] * att->aux_quat[2] + att->aux_quat[3] * att->aux_quat[3];
        if (qn > 1e-6f) {
            memcpy(ag->rot, att->aux_quat, sizeof(ag->rot));
            ag->has_rot = 1;
        }
        ag->attach_bone_crc = att->aux_sym;
    }

    const twd_prop_entry_t *asc = twd_propset_find(&ag->props, "Render Axis Scale");
    if (asc && asc->kind == TWD_PROP_VEC3) {
        ag->scale[0] = asc->val.vec[0];
        ag->scale[1] = asc->val.vec[1];
        ag->scale[2] = asc->val.vec[2];
    }
    float gscale = twd_propset_get_f32(&ag->props, "Render Global Scale", 1.0f);
    if (gscale > 0.0f) {
        ag->scale[0] *= gscale;
        ag->scale[1] *= gscale;
        ag->scale[2] *= gscale;
    }

    const char *mesh = twd_propset_get_str(&ag->props, "Render Mesh", NULL);
    if (mesh) {
        sc_copy_str(ag->render_mesh, sizeof(ag->render_mesh), mesh);
    } else if (ag->name[0] != '\0') {
        char mname[160];
        size_t nl = strlen(ag->name);
        if (nl + 9u <= sizeof(mname)) {
            memcpy(mname, ag->name, nl);
            memcpy(mname + nl, ".d3dmesh", 9u);
            if (twd_ttarch2_exists_mounted(mname)) {
                sc_copy_str(ag->render_mesh, sizeof(ag->render_mesh), mname);
            }
        }
    }

    const char *ui_txt = twd_propset_get_str(&ag->props, "UI Text", NULL);
    if (ui_txt) sc_copy_str(ag->ui_text, sizeof(ag->ui_text), ui_txt);
}

void twd_scene_free(twd_scene_t *sc) {
    if (!sc) return;
    if (sc->agents) {
        for (uint32_t i = 0u; i < sc->agent_count; ++i) {
            twd_propset_free(&sc->agents[i].props);
        }
        free(sc->agents);
    }
    memset(sc, 0, sizeof(*sc));
}

int twd_scene_parse_memory(const void *data, size_t size, twd_scene_t *out) {
    if (!data || !out || size < 16u) return -1;
    memset(out, 0, sizeof(*out));

    twd_metastream_header_t ms;
    if (twd_metastream_parse_header(data, size, &ms) != 0) {
        return -1;
    }

    const uint8_t *buf = (const uint8_t *)data;
    size_t pos = ms.payload_offset;
    size_t limit = size;
    if (ms.default_size > 0u && ms.payload_offset <= size &&
        (size_t)ms.default_size <= size - ms.payload_offset) {
        limit = ms.payload_offset + (size_t)ms.default_size;
    }

    /* mbHidden (bool) */
    if (pos + 1u > limit) return -1;
    out->hidden = (buf[pos++] & 1u) ? 1 : 0;
    out->active = 1;

    /* mName (blocked String) */
    size_t bs = 0u, be = 0u;
    if (sc_read_block(buf, limit, &pos, &bs, &be) != 0) return -1;
    sc_read_meta_string(buf + bs, be - bs, out->name, sizeof(out->name));

    /* mReferencedScenes (blocked DCArray<Handle<Scene>>) */
    if (sc_read_block(buf, limit, &pos, &bs, &be) != 0) return -1;
    if (be - bs >= 4u) {
        uint32_t rcnt = sc_rd_u32(buf + bs);
        size_t pay = (be - bs) - 4u;
        if (rcnt > 0u && pay >= (size_t)rcnt * 8u) {
            size_t stride = pay / (size_t)rcnt;
            uint32_t keep = (rcnt <= TWD_SCENE_MAX_REFS) ? rcnt : TWD_SCENE_MAX_REFS;
            for (uint32_t i = 0u; i < keep; ++i) {
                out->ref_scene_hashes[i] = sc_rd_u64(buf + bs + 4u + (size_t)i * stride);
            }
            out->ref_scene_count = keep;
        }
    }

    /* mAgentList (blocked AgentList -> uint32 agent_count + AgentInfo entries) */
    if (sc_read_block(buf, limit, &pos, &bs, &be) != 0) return -1;
    if (be - bs < 4u) return -1;

    size_t apos = bs;
    uint32_t acnt = sc_rd_u32(buf + apos);
    apos += 4u;
    if (acnt > 4096u) return -1;

    if (acnt > 0u) {
        out->agents = (twd_scene_agent_t *)calloc((size_t)acnt, sizeof(twd_scene_agent_t));
        if (!out->agents) return -1;
        out->agent_cap = acnt;
        for (uint32_t i = 0u; i < acnt; ++i) {
            twd_scene_agent_t *ag = &out->agents[out->agent_count];
            size_t ns = 0u, ne = 0u;
            if (sc_read_block(buf, be, &apos, &ns, &ne) != 0) {
                twd_scene_free(out);
                return -1;
            }
            sc_read_meta_string(buf + ns, ne - ns, ag->name, sizeof(ag->name));
            ag->visible = 1;

            if (apos + 12u > be) {
                twd_scene_free(out);
                return -1;
            }
            /* mAgentSceneProps may be directly inline PropertySet or prefixed by a 4-byte Meta block. */
            uint32_t head0 = sc_rd_u32(buf + apos);
            uint32_t head1 = sc_rd_u32(buf + apos + 4u);
            size_t prop_end = be;
            if (head0 >= 16u && head1 <= 16u && (size_t)head0 <= be - apos) {
                prop_end = apos + (size_t)head0;
                apos += 4u;
            }
            size_t consumed = 0u;
            if (twd_propset_parse_stream(buf + apos, prop_end - apos, &consumed, &ag->props) != 0) {
                twd_scene_free(out);
                return -1;
            }
            apos = (prop_end < be) ? prop_end : (apos + consumed);
            sc_populate_agent_fields(ag);
            out->agent_count++;
        }
    }
    return 0;
}

twd_scene_agent_t *twd_scene_find_agent(twd_scene_t *sc, const char *agent_name) {
    if (!sc || !sc->agents || !agent_name) return NULL;
    for (uint32_t i = 0u; i < sc->agent_count; ++i) {
        if (sc_str_eq_nocase(sc->agents[i].name, agent_name)) {
            return &sc->agents[i];
        }
    }
    return NULL;
}

/* ---------- Runtime Scene & Agent Registry ---------- */

#define TWD_SCENE_MGR_CAP 32u

struct twd_scene_mgr {
    twd_scene_t scenes[TWD_SCENE_MGR_CAP];
    uint32_t scene_count;
};

twd_scene_mgr_t *twd_scene_mgr_create(void) {
    return (twd_scene_mgr_t *)calloc(1u, sizeof(twd_scene_mgr_t));
}

void twd_scene_mgr_destroy(twd_scene_mgr_t *mgr) {
    if (!mgr) return;
    twd_scene_mgr_remove_all(mgr);
    free(mgr);
}

void twd_scene_mgr_remove_all(twd_scene_mgr_t *mgr) {
    if (!mgr) return;
    for (uint32_t i = 0u; i < mgr->scene_count; ++i) {
        twd_scene_free(&mgr->scenes[i]);
    }
    mgr->scene_count = 0u;
}

static int sc_try_load_vfs_scene(const char *scene_name, twd_scene_t *out) {
    if (!scene_name || scene_name[0] == '\0') return -1;
    const char *candidates[2];
    char with_ext[160];
    candidates[0] = scene_name;
    size_t sl = strlen(scene_name);
    if (sl < 6u || !sc_str_eq_nocase(scene_name + sl - 6u, ".scene")) {
        if (sl + 7u < sizeof(with_ext)) {
            memcpy(with_ext, scene_name, sl);
            memcpy(with_ext + sl, ".scene", 7u);
            candidates[1] = with_ext;
        } else {
            candidates[1] = NULL;
        }
    } else {
        candidates[1] = NULL;
    }

    for (size_t i = 0u; i < 2u; ++i) {
        if (!candidates[i]) continue;
        size_t sz = 0u;
        void *buf = twd_asset_read_alloc(candidates[i], &sz);
        if (buf) {
            int rc = twd_scene_parse_memory(buf, sz, out);
            twd_asset_free(buf);
            if (rc == 0) {
                if (out->name[0] == '\0') {
                    sc_copy_str(out->name, sizeof(out->name), scene_name);
                }
                return 0;
            }
        }
    }
    return -1;
}

int twd_scene_mgr_add(twd_scene_mgr_t *mgr, const char *scene_name) {
    if (!mgr || !scene_name || scene_name[0] == '\0') return -1;
    twd_scene_t *existing = twd_scene_mgr_find(mgr, scene_name);
    if (existing) {
        existing->active = 1;
        existing->hidden = 0;
        return 0;
    }
    if (mgr->scene_count >= TWD_SCENE_MGR_CAP) return -1;

    twd_scene_t *slot = &mgr->scenes[mgr->scene_count];
    memset(slot, 0, sizeof(*slot));
    if (sc_try_load_vfs_scene(scene_name, slot) != 0) {
        sc_copy_str(slot->name, sizeof(slot->name), scene_name);
        slot->active = 1;
        slot->hidden = 0;
    }
    mgr->scene_count++;
    return 0;
}

int twd_scene_mgr_open(twd_scene_mgr_t *mgr, const char *scene_name) {
    if (!mgr || !scene_name || scene_name[0] == '\0') return -1;
    twd_scene_mgr_remove_all(mgr);
    return twd_scene_mgr_add(mgr, scene_name);
}

int twd_scene_mgr_remove(twd_scene_mgr_t *mgr, const char *scene_name) {
    if (!mgr || !scene_name) return -1;
    for (uint32_t i = 0u; i < mgr->scene_count; ++i) {
        if (sc_str_eq_nocase(mgr->scenes[i].name, scene_name)) {
            twd_scene_free(&mgr->scenes[i]);
            for (uint32_t j = i + 1u; j < mgr->scene_count; ++j) {
                mgr->scenes[j - 1u] = mgr->scenes[j];
            }
            memset(&mgr->scenes[mgr->scene_count - 1u], 0, sizeof(twd_scene_t));
            mgr->scene_count--;
            return 0;
        }
    }
    return -1;
}

int twd_scene_mgr_hide(twd_scene_mgr_t *mgr, const char *scene_name, int hidden) {
    twd_scene_t *sc = twd_scene_mgr_find(mgr, scene_name);
    if (!sc) return -1;
    sc->hidden = hidden ? 1 : 0;
    return 0;
}

twd_scene_t *twd_scene_mgr_find(twd_scene_mgr_t *mgr, const char *scene_name) {
    if (!mgr || !scene_name) return NULL;
    for (uint32_t i = 0u; i < mgr->scene_count; ++i) {
        if (sc_str_eq_nocase(mgr->scenes[i].name, scene_name)) {
            return &mgr->scenes[i];
        }
    }
    return NULL;
}

int twd_scene_mgr_add_agent(
    twd_scene_mgr_t *mgr, const char *scene_name, const char *agent_name, const float pos[3]) {
    if (!mgr || !agent_name || agent_name[0] == '\0') return -1;
    twd_scene_t *sc = scene_name ? twd_scene_mgr_find(mgr, scene_name)
                                 : (mgr->scene_count > 0u ? &mgr->scenes[0] : NULL);
    if (!sc) return -1;
    twd_scene_agent_t *dup = twd_scene_find_agent(sc, agent_name);
    if (dup) {
        if (pos) memcpy(dup->pos, pos, sizeof(dup->pos));
        return 0;
    }
    if (sc->agent_count >= sc->agent_cap) {
        uint32_t ncap = (sc->agent_cap == 0u) ? 8u : sc->agent_cap * 2u;
        twd_scene_agent_t *na = (twd_scene_agent_t *)realloc(
            sc->agents, (size_t)ncap * sizeof(twd_scene_agent_t));
        if (!na) return -1;
        sc->agents = na;
        sc->agent_cap = ncap;
    }
    twd_scene_agent_t *ag = &sc->agents[sc->agent_count++];
    memset(ag, 0, sizeof(*ag));
    sc_copy_str(ag->name, sizeof(ag->name), agent_name);
    ag->visible = 1;
    ag->rot[3] = 1.0f;
    ag->scale[0] = 1.0f;
    ag->scale[1] = 1.0f;
    ag->scale[2] = 1.0f;
    if (pos) memcpy(ag->pos, pos, sizeof(ag->pos));
    return 0;
}

twd_scene_agent_t *twd_scene_mgr_find_agent(
    twd_scene_mgr_t *mgr, const char *agent_name, const char *opt_scene_name) {
    if (!mgr || !agent_name) return NULL;
    if (opt_scene_name && opt_scene_name[0] != '\0') {
        twd_scene_t *sc = twd_scene_mgr_find(mgr, opt_scene_name);
        return sc ? twd_scene_find_agent(sc, agent_name) : NULL;
    }
    for (uint32_t i = 0u; i < mgr->scene_count; ++i) {
        twd_scene_agent_t *ag = twd_scene_find_agent(&mgr->scenes[i], agent_name);
        if (ag) return ag;
    }
    return NULL;
}

uint32_t twd_scene_mgr_scene_count(const twd_scene_mgr_t *mgr) {
    return mgr ? mgr->scene_count : 0u;
}

uint32_t twd_scene_mgr_total_agent_count(const twd_scene_mgr_t *mgr) {
    if (!mgr) return 0u;
    uint32_t total = 0u;
    for (uint32_t i = 0u; i < mgr->scene_count; ++i) {
        total += mgr->scenes[i].agent_count;
    }
    return total;
}

const char *twd_scene_mgr_primary_name(const twd_scene_mgr_t *mgr) {
    if (!mgr || mgr->scene_count == 0u) return NULL;
    return mgr->scenes[0].name;
}

/* ---------- Language Database (.landb) Localization Parser ---------- */

void twd_landb_free(twd_landb_t *lb) {
    if (!lb) return;
    if (lb->entries) {
        for (uint32_t i = 0u; i < lb->entry_count; ++i) {
            free(lb->entries[i].speaker);
            free(lb->entries[i].text);
        }
        free(lb->entries);
    }
    memset(lb, 0, sizeof(*lb));
}

int twd_landb_parse_memory(const void *data, size_t size, twd_landb_t *out) {
    if (!data || !out || size < 24u) return -1;
    memset(out, 0, sizeof(*out));

    twd_metastream_header_t ms;
    if (twd_metastream_parse_header(data, size, &ms) != 0) {
        return -1;
    }
    const uint8_t *buf = (const uint8_t *)data;
    size_t pos = ms.payload_offset;
    size_t limit = size;
    if (ms.default_size > 0u && ms.payload_offset <= size &&
        (size_t)ms.default_size <= size - ms.payload_offset) {
        limit = ms.payload_offset + (size_t)ms.default_size;
    }

    if (pos + 20u > limit) return -1;
    /* MetaBlock(2x u32 = 12B) + uint32 count(+12) + uint32 array_bytes(+16) */
    uint32_t cnt_res = sc_rd_u32(buf + pos + 12u);
    uint32_t arr_sz = sc_rd_u32(buf + pos + 16u);
    if (arr_sz < 4u || (size_t)arr_sz > limit - (pos + 16u)) {
        return -1;
    }
    size_t res_end = pos + 16u + (size_t)arr_sz;
    size_t cur = pos + 20u;
    if (cnt_res == 0u || cnt_res > 65536u) return 0;

    out->entries = (twd_landb_entry_t *)calloc((size_t)cnt_res, sizeof(twd_landb_entry_t));
    if (!out->entries) return -1;

    for (uint32_t i = 0u; i < cnt_res && cur + 24u <= res_end; ++i) {
        uint32_t rid = sc_rd_u32(buf + cur + 4u);
        uint64_t anim = sc_rd_u64(buf + cur + 8u);
        size_t p2 = cur + 24u;
        int ok = 1;
        for (int bi = 0; bi < 3; ++bi) {
            if (sc_read_block(buf, res_end, &p2, NULL, NULL) != 0) {
                ok = 0;
                break;
            }
        }
        if (!ok || p2 + 4u > res_end) break;
        p2 += 4u; /* pad/flags */

        size_t ts = 0u, te = 0u;
        if (sc_read_block(buf, res_end, &p2, &ts, &te) != 0) break;
        size_t tp = ts;
        size_t ss = 0u, se = 0u;
        if (sc_read_block(buf, te, &tp, &ss, &se) != 0) break;
        size_t ls = 0u, le = 0u;
        if (sc_read_block(buf, te, &tp, &ls, &le) != 0) break;

        char *spk = NULL;
        if (se - ss >= 4u) {
            uint32_t slen = sc_rd_u32(buf + ss);
            size_t avail = (se - ss) - 4u;
            size_t cp = ((size_t)slen <= avail) ? (size_t)slen : avail;
            spk = (char *)malloc(cp + 1u);
            if (!spk) {
                twd_landb_free(out);
                return -1;
            }
            if (cp > 0u) memcpy(spk, buf + ss + 4u, cp);
            spk[cp] = '\0';
        }

        char *txt = NULL;
        if (le - ls >= 4u) {
            uint32_t slen = sc_rd_u32(buf + ls);
            size_t avail = (le - ls) - 4u;
            size_t cp = ((size_t)slen <= avail) ? (size_t)slen : avail;
            txt = (char *)malloc(cp + 1u);
            if (!txt) {
                free(spk);
                twd_landb_free(out);
                return -1;
            }
            if (cp > 0u) memcpy(txt, buf + ls + 4u, cp);
            txt[cp] = '\0';
        }
        /* Trailing per-entry metadata block */
        if (sc_read_block(buf, res_end, &p2, NULL, NULL) != 0) {
            free(spk);
            free(txt);
            break;
        }

        out->entries[out->entry_count].res_id = rid;
        out->entries[out->entry_count].anim_crc64 = anim;
        out->entries[out->entry_count].speaker = spk;
        out->entries[out->entry_count].text = txt;
        out->entry_count++;
        cur = p2;
    }
    return 0;
}

const char *twd_landb_find_text(const twd_landb_t *lb, uint32_t res_id) {
    if (!lb || !lb->entries) return NULL;
    for (uint32_t i = 0u; i < lb->entry_count; ++i) {
        if (lb->entries[i].res_id == res_id) return lb->entries[i].text;
    }
    return NULL;
}

void twd_landb_strip_markup(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0u) return;
    dst[0] = '\0';
    if (!src) return;
    size_t out = 0u;
    for (const char *p = src; *p && out + 1u < cap; ) {
        if (*p == '^') {
            const char *q = strchr(p + 1, '^');
            if (q) {
                p = q + 1;
                continue;
            }
        } else if (*p == '<') {
            const char *q = strchr(p + 1, '>');
            if (q) {
                p = q + 1;
                continue;
            }
        } else if (*p == '[') {
            const char *q = strchr(p + 1, ']');
            if (q && (size_t)(q - (p + 1)) <= 48u) {
                p = q + 1;
                continue;
            }
        } else if ((uint8_t)p[0] == 0xe2u && (uint8_t)p[1] == 0x80u && (uint8_t)p[2] != 0u) {
            /* Normalize UTF-8 smart quotes/dashes/ellipsis so bitmap fonts without U+2018..U+2026 glyph slots stay legible */
            uint8_t b2 = (uint8_t)p[2];
            if (b2 == 0x98u || b2 == 0x99u) {
                dst[out++] = '\'';
                p += 3;
                continue;
            } else if (b2 == 0x9cu || b2 == 0x9du) {
                dst[out++] = '"';
                p += 3;
                continue;
            } else if (b2 == 0x93u || b2 == 0x94u) {
                dst[out++] = '-';
                p += 3;
                continue;
            } else if (b2 == 0xa6u) {
                for (int ei = 0; ei < 3 && out + 1u < cap; ++ei) dst[out++] = '.';
                p += 3;
                continue;
            }
        }
        if (*p == ' ' && out > 0u && dst[out - 1u] == ' ') {
            ++p;
            continue;
        }
        dst[out++] = *p++;
    }
    while (out > 0u && dst[out - 1u] == ' ') out--;
    dst[out] = '\0';
}

/* ---------- Dialogue Graph (.dlog) & Choreography (.chore) Parsers ---------- */

typedef struct sc_dlog_idx {
    uint32_t res_id;
    uint32_t lb_idx;
} sc_dlog_idx_t;

static int sc_dlog_idx_cmp(const void *a, const void *b) {
    const sc_dlog_idx_t *pa = (const sc_dlog_idx_t *)a;
    const sc_dlog_idx_t *pb = (const sc_dlog_idx_t *)b;
    if (pa->res_id < pb->res_id) return -1;
    if (pa->res_id > pb->res_id) return 1;
    return 0;
}

static void sc_u32_to_wav(uint32_t v, char *buf, size_t cap) {
    char tmp[16];
    size_t i = sizeof(tmp);
    tmp[--i] = '\0';
    do {
        tmp[--i] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && i > 0u);
    size_t nl = sizeof(tmp) - 1u - i;
    if (!buf || cap < nl + 5u) {
        if (buf && cap > 0u) buf[0] = '\0';
        return;
    }
    memcpy(buf, &tmp[i], nl);
    memcpy(buf + nl, ".wav", 5u);
}

void twd_dlog_free(twd_dlog_t *dl) {
    if (!dl) return;
    free(dl->lines);
    memset(dl, 0, sizeof(*dl));
}

int twd_dlog_parse_memory(const void *data, size_t size, const twd_landb_t *lb, twd_dlog_t *out) {
    if (!data || !lb || !out || size < 24u) return -1;
    memset(out, 0, sizeof(*out));
    if (lb->entry_count == 0u || !lb->entries) return 0;

    twd_metastream_header_t ms;
    if (twd_metastream_parse_header(data, size, &ms) != 0) return -1;
    const uint8_t *buf = (const uint8_t *)data;
    size_t limit = size;
    if (ms.default_size > 0u && ms.payload_offset <= size &&
        (size_t)ms.default_size <= size - ms.payload_offset) {
        limit = ms.payload_offset + (size_t)ms.default_size;
    }

    size_t pos = ms.payload_offset;
    for (size_t k = pos; k + 16u <= limit && k < pos + 64u; ++k) {
        uint32_t sl = sc_rd_u32(buf + k);
        if (sl >= 5u && sl < sizeof(out->name) && k >= 4u &&
            sc_rd_u32(buf + k - 4u) == sl + 8u && k + 4u + sl <= limit) {
            if (k + 4u + sl >= 9u && memcmp(buf + k + sl - 1u, ".dlog", 5u) == 0) {
                memcpy(out->name, buf + k + 4u, (size_t)sl);
                out->name[sl] = '\0';
                break;
            }
        }
    }

    sc_dlog_idx_t *idx_tab = (sc_dlog_idx_t *)malloc((size_t)lb->entry_count * sizeof(sc_dlog_idx_t));
    if (!idx_tab) return -1;
    uint32_t min_id = 0xffffffffu, max_id = 0u, valid_cnt = 0u;
    for (uint32_t i = 0u; i < lb->entry_count; ++i) {
        uint32_t rid = lb->entries[i].res_id;
        if (rid == 0u) continue;
        idx_tab[valid_cnt].res_id = rid;
        idx_tab[valid_cnt].lb_idx = i;
        if (rid < min_id) min_id = rid;
        if (rid > max_id) max_id = rid;
        valid_cnt++;
    }
    if (valid_cnt == 0u) {
        free(idx_tab);
        return 0;
    }
    qsort(idx_tab, (size_t)valid_cnt, sizeof(idx_tab[0]), sc_dlog_idx_cmp);

    uint8_t *seen = (uint8_t *)calloc((size_t)lb->entry_count, 1u);
    twd_dlog_line_t *raw_lines = (twd_dlog_line_t *)calloc((size_t)lb->entry_count, sizeof(twd_dlog_line_t));
    if (!seen || !raw_lines) {
        free(idx_tab);
        free(seen);
        free(raw_lines);
        return -1;
    }

    uint32_t nlines = 0u;
    for (size_t p = ms.payload_offset; p + 4u <= limit && nlines < lb->entry_count; ++p) {
        uint32_t v = sc_rd_u32(buf + p);
        if (v < min_id || v > max_id) continue;
        uint32_t lo = 0u, hi = valid_cnt;
        const sc_dlog_idx_t *hit = NULL;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2u;
            if (idx_tab[mid].res_id < v) lo = mid + 1u;
            else if (idx_tab[mid].res_id > v) hi = mid;
            else { hit = &idx_tab[mid]; break; }
        }
        if (!hit || seen[hit->lb_idx]) continue;
        seen[hit->lb_idx] = 1u;

        const twd_landb_entry_t *le = &lb->entries[hit->lb_idx];
        if (!le->text || le->text[0] == '\0') continue;

        twd_dlog_line_t *dl = &raw_lines[nlines];
        dl->dlog_offset = (uint32_t)p;
        dl->res_id = le->res_id;
        sc_copy_str(dl->speaker, sizeof(dl->speaker), le->speaker ? le->speaker : "");
        twd_landb_strip_markup(le->text, dl->text, sizeof(dl->text));
        for (size_t ci = 0u; dl->text[ci] != '\0'; ++ci) {
            if (dl->text[ci] == '\n' || dl->text[ci] == '\r') dl->text[ci] = ' ';
        }
        if (dl->text[0] == '\0') continue;
        char wav[32];
        sc_u32_to_wav(le->res_id, wav, sizeof(wav));
        dl->has_voice = (wav[0] != '\0' && twd_ttarch2_exists_mounted(wav)) ? 1 : 0;
        nlines++;
        p += 3u;
    }

    /* Detect first real interactive choice prompt group (2..4 empty-speaker options followed by spoken responses) */
    for (uint32_t i = 0u; i + 2u < nlines && out->choice_count == 0u; ++i) {
        if (raw_lines[i].has_voice || raw_lines[i].speaker[0] != '\0' || strlen(raw_lines[i].text) > 64u) continue;
        uint32_t j = i;
        while (j < nlines && (j - i) < TWD_DLOG_MAX_CHOICES &&
               !raw_lines[j].has_voice && raw_lines[j].speaker[0] == '\0' &&
               strlen(raw_lines[j].text) <= 64u &&
               (j == i || ((raw_lines[j].dlog_offset - raw_lines[j - 1u].dlog_offset) >= 80u &&
                           (raw_lines[j].dlog_offset - raw_lines[j - 1u].dlog_offset) <= 1024u))) {
            j++;
        }
        uint32_t ccnt = j - i;
        if (ccnt >= 2u) {
            uint32_t resp_cnt = 0u;
            for (uint32_t k = j; k < nlines && k < j + ccnt; ++k) {
                if (raw_lines[k].speaker[0] != '\0' &&
                    (raw_lines[k].dlog_offset - raw_lines[j - 1u].dlog_offset) <= 4096u) {
                    resp_cnt++;
                }
            }
            if (resp_cnt >= 1u) {
                for (uint32_t c = 0u; c < ccnt; ++c) {
                    twd_dlog_choice_t *ch = &out->choices[c];
                    ch->res_id = raw_lines[i + c].res_id;
                    sc_copy_str(ch->label, sizeof(ch->label), raw_lines[i + c].text);
                    if (j + c < nlines) {
                        ch->next_res_id = raw_lines[j + c].res_id;
                        sc_copy_str(ch->speaker, sizeof(ch->speaker), raw_lines[j + c].speaker);
                        sc_copy_str(ch->response, sizeof(ch->response), raw_lines[j + c].text);
                    }
                }
                out->choice_count = ccnt;
                out->choice_trigger_index = (i > 0u) ? (i - 1u) : 0u;
            }
        }
    }

    if (nlines > 0u) {
        out->lines = (twd_dlog_line_t *)malloc((size_t)nlines * sizeof(twd_dlog_line_t));
        if (out->lines) {
            memcpy(out->lines, raw_lines, (size_t)nlines * sizeof(twd_dlog_line_t));
            out->line_count = nlines;
        }
    }

    free(idx_tab);
    free(seen);
    free(raw_lines);
    return 0;
}

typedef struct sc_chore_res_rec {
    size_t offset;
    uint64_t res_crc;
    uint64_t type_crc;
    float length_sec;
    int32_t priority;
    uint32_t flags;
    float start_time;
    float end_time;
} sc_chore_res_rec_t;

typedef struct sc_chore_agent_link {
    char agent_name[64];
    uint32_t res_idx;
} sc_chore_agent_link_t;

static void sc_chore_parse_clips(const uint8_t *cd, size_t limit, size_t start_off, twd_chore_t *out) {
    if (!cd || !out || start_off + 32u > limit) return;

    size_t link_cap = 256u, link_cnt = 0u;
    sc_chore_agent_link_t *links = (sc_chore_agent_link_t *)calloc(link_cap, sizeof(*links));
    if (!links) return;

    /* First find ChoreAgent resource index tables at the tail of the chore payload:
       [u32 eb == sl + 8][u32 sl][char name[sl]][u32 pad0][u32 span == 8 + nres*4][u32 nres][u32 res_idx[nres]] */
    size_t first_agent_off = limit;
    char seen_agents[128][64];
    uint32_t seen_cnt = 0u;
    for (size_t p = start_off; p + 24u <= limit; ++p) {
        uint32_t aeb = sc_rd_u32(cd + p);
        uint32_t al = sc_rd_u32(cd + p + 4u);
        if (aeb != al + 8u || al < 2u || al >= 64u || p + 4u + (size_t)aeb + 12u > limit) {
            continue;
        }
        int ascii_ok = 1;
        for (uint32_t j = 0u; j < al; ++j) {
            uint8_t ch = cd[p + 8u + j];
            if (ch < 32u || ch > 126u) { ascii_ok = 0; break; }
        }
        if (!ascii_ok) continue;

        size_t aq = p + 4u + (size_t)aeb;
        uint32_t span = sc_rd_u32(cd + aq);
        uint32_t nres = sc_rd_u32(cd + aq + 4u);
        if (nres == 0u || nres > 512u || aq + 8u + (size_t)nres * 4u > limit) continue;
        if (span != 8u + nres * 4u) continue;

        int idx_ok = 1;
        for (uint32_t ri = 0u; ri < nres; ++ri) {
            if (sc_rd_u32(cd + aq + 8u + (size_t)ri * 4u) >= 1024u) {
                idx_ok = 0;
                break;
            }
        }
        if (!idx_ok) continue;

        char aname[64];
        memcpy(aname, cd + p + 8u, al);
        aname[al] = '\0';

        /* Stop before any secondary cut/actor section if an agent repeats */
        int repeated = 0;
        for (uint32_t si = 0u; si < seen_cnt; ++si) {
            if (sc_str_eq_nocase(seen_agents[si], aname)) {
                repeated = 1;
                break;
            }
        }
        if (repeated && first_agent_off < limit) {
            break;
        }
        if (seen_cnt < 128u) {
            sc_copy_str(seen_agents[seen_cnt++], sizeof(seen_agents[0]), aname);
        }
        if (p < first_agent_off) first_agent_off = p;

        for (uint32_t ri = 0u; ri < nres; ++ri) {
            if (link_cnt >= link_cap) {
                size_t nc = link_cap * 2u;
                sc_chore_agent_link_t *nl = (sc_chore_agent_link_t *)realloc(links, nc * sizeof(*links));
                if (!nl) break;
                links = nl;
                link_cap = nc;
            }
            sc_copy_str(links[link_cnt].agent_name, sizeof(links[link_cnt].agent_name), aname);
            links[link_cnt].res_idx = sc_rd_u32(cd + aq + 8u + (size_t)ri * 4u);
            link_cnt++;
        }
        p = aq + 4u + (size_t)span - 1u;
    }

    size_t res_cap = 256u, res_cnt = 0u;
    sc_chore_res_rec_t *res = (sc_chore_res_rec_t *)calloc(res_cap, sizeof(*res));
    if (!res) {
        free(links);
        return;
    }

    size_t res_limit = (first_agent_off < limit) ? first_agent_off : limit;
    for (size_t k = start_off; k + 32u <= res_limit; ++k) {
        if (sc_rd_u32(cd + k) != 2u) continue;
        uint64_t crc = sc_rd_u64(cd + k + 4u);
        if (crc == 0ULL) continue;
        uint32_t len_bits = sc_rd_u32(cd + k + 12u);
        float len = sc_rd_f32(cd + k + 12u);
        int32_t pri = (int32_t)sc_rd_u32(cd + k + 16u);
        uint32_t fl = sc_rd_u32(cd + k + 20u);
        uint32_t nb = sc_rd_u32(cd + k + 24u);
        if (!(len >= 0.0f && len < 10000.0f)) continue;
        if (len_bits != 0u && (len_bits & 0x7f800000u) == 0u) continue;
        if (pri < -10000 || pri > 200000) continue;
        if (nb != 8u) continue;
        if (!(fl <= 0x1000u || sc_rd_u32(cd + k + 28u) == 0u)) continue;

        uint64_t type_crc = 0ULL;
        for (size_t d = 24u; d <= 64u && k + d + 20u <= res_limit; d += 4u) {
            if (sc_rd_u32(cd + k + d) == 0x14u && sc_rd_u64(cd + k + d + 4u) == crc) {
                type_crc = sc_rd_u64(cd + k + d + 12u);
                break;
            }
        }

        if (res_cnt >= res_cap) {
            size_t nc = res_cap * 2u;
            sc_chore_res_rec_t *nr = (sc_chore_res_rec_t *)realloc(res, nc * sizeof(*res));
            if (!nr) break;
            res = nr;
            res_cap = nc;
        }
        res[res_cnt].offset = k;
        res[res_cnt].res_crc = crc;
        res[res_cnt].type_crc = type_crc;
        res[res_cnt].length_sec = len;
        res[res_cnt].priority = pri;
        res[res_cnt].flags = fl;
        res[res_cnt].start_time = 0.0f;
        res[res_cnt].end_time = len;
        res_cnt++;
        k += 28u;
    }

    for (size_t ri = 0u; ri < res_cnt; ++ri) {
        size_t rs = res[ri].offset;
        size_t re = (ri + 1u < res_cnt) ? res[ri + 1u].offset : res_limit;
        for (size_t x = rs + 28u; x + 16u <= re; ++x) {
            if (sc_rd_u32(cd + x) == 21u && sc_rd_u32(cd + x + 4u) == 1u) {
                float f0 = sc_rd_f32(cd + x + 8u);
                float f1 = sc_rd_f32(cd + x + 12u);
                if (f0 >= 0.0f && f1 > f0 && f1 <= 36000.0f) {
                    res[ri].start_time = f0;
                    res[ri].end_time = f1;
                }
            }
        }
    }

    /* Emit twd_chore_clip_t for linked animation resources (0x774cfa08ca715d06 = Animation) */
    size_t clip_cap = 0u;
    for (size_t li = 0u; li < link_cnt; ++li) {
        uint32_t ridx = links[li].res_idx;
        if ((size_t)ridx >= res_cnt) continue;
        const sc_chore_res_rec_t *r = &res[ridx];
        if (r->type_crc != 0x774cfa08ca715d06ULL) continue;
        if (r->length_sec <= 0.0f) continue;

        if (out->clip_count >= clip_cap) {
            size_t nc = (clip_cap == 0u) ? 32u : (clip_cap * 2u);
            twd_chore_clip_t *nc_arr = (twd_chore_clip_t *)realloc(out->clips, nc * sizeof(*nc_arr));
            if (!nc_arr) break;
            out->clips = nc_arr;
            clip_cap = nc;
        }
        twd_chore_clip_t *cl = &out->clips[out->clip_count++];
        memset(cl, 0, sizeof(*cl));
        cl->res_crc = r->res_crc;
        snprintf(cl->res_name, sizeof(cl->res_name), "crc_%016llx.anm",
            (unsigned long long)r->res_crc);
        sc_copy_str(cl->agent_name, sizeof(cl->agent_name), links[li].agent_name);
        cl->start_time = r->start_time;
        cl->end_time = (r->end_time > r->start_time) ? r->end_time : (r->start_time + r->length_sec);
        cl->length_sec = r->length_sec;
        cl->priority = r->priority;
        cl->loop = ((cl->end_time - cl->start_time) > (cl->length_sec + 0.05f) ||
                    (r->flags & 1u) != 0u) ? 1 : 0;
        cl->enabled = 1;
    }

    free(res);
    free(links);
}

void twd_chore_free(twd_chore_t *ch) {
    if (!ch) return;
    free(ch->clips);
    memset(ch, 0, sizeof(*ch));
}

int twd_chore_parse_memory(const void *data, size_t size, twd_chore_t *out) {
    if (!data || !out || size < 32u) return -1;
    memset(out, 0, sizeof(*out));

    twd_metastream_header_t ms;
    if (twd_metastream_parse_header(data, size, &ms) != 0) return -1;
    const uint8_t *buf = (const uint8_t *)data;
    size_t limit = size;
    if (ms.default_size > 0u && ms.payload_offset <= size &&
        (size_t)ms.default_size <= size - ms.payload_offset) {
        limit = ms.payload_offset + (size_t)ms.default_size;
    }

    size_t pos = ms.payload_offset;
    size_t bs = 0u, be = 0u;
    if (sc_read_block(buf, limit, &pos, &bs, &be) == 0) {
        sc_read_meta_string(buf + bs, be - bs, out->name, sizeof(out->name));
    }
    if (pos + 12u <= limit) {
        float len = sc_rd_f32(buf + pos + 4u);
        if (len > 0.01f && len < 36000.0f) out->length_sec = len;
        out->resource_count = sc_rd_u32(buf + pos + 8u);
    }

    /* Scan blocked ASCII identifiers inside .chore (scene name & ChoreAgent names) */
    for (size_t p = ms.payload_offset; p + 12u <= limit; ++p) {
        uint32_t sl = sc_rd_u32(buf + p);
        if (sl < 3u || sl > 80u || p < 4u || sc_rd_u32(buf + p - 4u) != sl + 8u || p + 4u + sl > limit) {
            continue;
        }
        int valid = 1;
        for (uint32_t k = 0u; k < sl; ++k) {
            uint8_t c = buf[p + 4u + k];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-')) {
                valid = 0;
                break;
            }
        }
        if (!valid) continue;

        if (sl > 6u && memcmp(buf + p + 4u + sl - 6u, ".scene", 6u) == 0) {
            if (out->scene_name[0] == '\0') {
                size_t cp = (sl < sizeof(out->scene_name) - 1u) ? sl : (sizeof(out->scene_name) - 1u);
                memcpy(out->scene_name, buf + p + 4u, cp);
                out->scene_name[cp] = '\0';
            }
            p += 4u + sl - 1u;
            continue;
        }
        if ((sl > 6u && memcmp(buf + p + 4u + sl - 6u, ".chore", 6u) == 0) ||
            strncmp((const char *)(buf + p + 4u), "Style", 5u) == 0 ||
            strstr((const char *)(buf + p + 4u), "Transition") != NULL) {
            p += 4u + sl - 1u;
            continue;
        }
        if (out->agent_count < TWD_CHORE_MAX_AGENTS) {
            int dup = 0;
            char cand[64];
            size_t cp = (sl < sizeof(cand) - 1u) ? sl : (sizeof(cand) - 1u);
            memcpy(cand, buf + p + 4u, cp);
            cand[cp] = '\0';
            for (uint32_t ai = 0u; ai < out->agent_count; ++ai) {
                if (sc_str_eq_nocase(out->agents[ai].name, cand)) { dup = 1; break; }
            }
            if (!dup) {
                twd_chore_agent_ref_t *ar = &out->agents[out->agent_count++];
                memset(ar, 0, sizeof(*ar));
                sc_copy_str(ar->name, sizeof(ar->name), cand);
                ar->end_time = out->length_sec;
                /* Look shortly ahead for Runtime: Visible override (0x9c3c5c9dcb9e790e -> '0'/'1') */
                size_t scan_e = p + 4u + sl + 128u;
                if (scan_e > limit) scan_e = limit;
                for (size_t sp = p + 4u + sl; sp + 20u <= scan_e; ++sp) {
                    if (sc_rd_u64(buf + sp) == 0x9c3c5c9dcb9e790eULL &&
                        buf[sp + 8u] == 0x01u && (buf[sp + 9u] == '0' || buf[sp + 9u] == '1')) {
                        ar->visible = (buf[sp + 9u] == '1') ? 1 : 0;
                        ar->has_visible = 1;
                        break;
                    }
                }
            }
        }
        p += 4u + sl - 1u;
    }
    if (limit > ms.payload_offset) {
        size_t scan_off = (pos + 12u <= limit) ? (pos + 12u - ms.payload_offset) : 0u;
        sc_chore_parse_clips(buf + ms.payload_offset, limit - ms.payload_offset, scan_off, out);
    }
    return 0;
}

uint32_t twd_chore_sample_agent_clips(
    const twd_chore_t *ch,
    const char *agent_name,
    float chore_time_sec,
    twd_chore_active_clip_t *out_clips,
    uint32_t max_clips) {
    if (!ch || !agent_name || agent_name[0] == '\0' || !out_clips || max_clips == 0u) return 0u;
    if (chore_time_sec < 0.0f) chore_time_sec = 0.0f;

    uint32_t cnt = 0u;
    for (uint32_t i = 0u; i < ch->clip_count; ++i) {
        const twd_chore_clip_t *cl = &ch->clips[i];
        if (!cl->enabled || cl->length_sec <= 0.0f) continue;
        if (!sc_str_eq_nocase(cl->agent_name, agent_name)) continue;
        if (chore_time_sec < cl->start_time || chore_time_sec > cl->end_time) continue;

        float elapsed = chore_time_sec - cl->start_time;
        float lt = elapsed;
        if (cl->loop || (cl->end_time - cl->start_time) > (cl->length_sec + 0.001f)) {
            lt = fmodf(elapsed, cl->length_sec);
            if (lt < 0.0f) lt += cl->length_sec;
        } else if (lt > cl->length_sec) {
            lt = cl->length_sec;
        }
        if (cnt < max_clips) {
            out_clips[cnt].clip = cl;
            out_clips[cnt].local_time_sec = lt;
            out_clips[cnt].weight = 1.0f;
            cnt++;
        }
    }

    /* Sort ascending by priority so lower-priority base tracks evaluate before higher-priority overrides/additives */
    for (uint32_t i = 1u; i < cnt; ++i) {
        twd_chore_active_clip_t tmp = out_clips[i];
        uint32_t j = i;
        while (j > 0u && out_clips[j - 1u].clip->priority > tmp.clip->priority) {
            out_clips[j] = out_clips[j - 1u];
            j--;
        }
        out_clips[j] = tmp;
    }
    return cnt;
}

void twd_chore_apply_scene(const twd_chore_t *ch, float time_sec, twd_scene_t *sc) {
    if (!ch || !sc || time_sec < 0.0f) return;
    for (uint32_t i = 0u; i < ch->agent_count; ++i) {
        const twd_chore_agent_ref_t *ar = &ch->agents[i];
        if (!ar->has_visible) continue;
        twd_scene_agent_t *ag = twd_scene_find_agent(sc, ar->name);
        if (ag) {
            ag->visible = ar->visible ? 1 : 0;
        }
    }
}
