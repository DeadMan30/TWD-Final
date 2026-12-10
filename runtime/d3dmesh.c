/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_runtime.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint16_t dm_rd_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t dm_rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static int32_t dm_rd_i32(const uint8_t *p) {
    uint32_t v = dm_rd_u32(p);
    int32_t out = 0;
    memcpy(&out, &v, sizeof(out));
    return out;
}

static uint64_t dm_rd_u64(const uint8_t *p) {
    return (uint64_t)dm_rd_u32(p) | ((uint64_t)dm_rd_u32(p + 4u) << 32u);
}

static float dm_rd_f32(const uint8_t *p) {
    uint32_t v = dm_rd_u32(p);
    float out = 0.0f;
    memcpy(&out, &v, sizeof(out));
    return out;
}

static int dm_read_block(const uint8_t *buf, size_t limit, size_t *cursor,
                         size_t *out_start, size_t *out_end) {
    if (*cursor + 4u > limit) return -1;
    uint32_t blk_sz = dm_rd_u32(buf + *cursor);
    *cursor += 4u;
    if (blk_sz < 4u) return -1;
    size_t pay = (size_t)(blk_sz - 4u);
    if (pay > limit - *cursor) return -1;
    if (out_start) *out_start = *cursor;
    if (out_end) *out_end = *cursor + pay;
    *cursor += pay;
    return 0;
}

static void dm_read_string(const uint8_t *bs_ptr, size_t bs_len, char *dst, size_t cap) {
    if (!dst || cap == 0u) return;
    dst[0] = '\0';
    if (!bs_ptr || bs_len < 4u) return;
    uint32_t slen = dm_rd_u32(bs_ptr);
    size_t avail = bs_len - 4u;
    size_t cp = ((size_t)slen <= avail) ? (size_t)slen : avail;
    if (cp >= cap) cp = cap - 1u;
    if (cp > 0u) memcpy(dst, bs_ptr + 4u, cp);
    dst[cp] = '\0';
}

static void dm_parse_textures_block(const uint8_t *blk, size_t blk_len, twd_d3dmesh_t *out) {
    if (!blk || blk_len < 4u || !out) return;
    uint32_t cnt = dm_rd_u32(blk);
    if (cnt == 0u || cnt > 256u) return;
    size_t pos = 4u;
    for (uint32_t i = 0u; i < cnt && out->texture_count < TWD_D3DMESH_MAX_TEXTURES && pos < blk_len; ++i) {
        if (pos + 8u <= blk_len) {
            uint32_t inner_blk = dm_rd_u32(blk + pos);
            uint32_t slen = dm_rd_u32(blk + pos + 4u);
            if (inner_blk >= 8u && (size_t)inner_blk <= blk_len - pos && slen == inner_blk - 8u) {
                char *dst = out->textures[out->texture_count];
                dm_read_string(blk + pos + 4u, (size_t)inner_blk - 4u, dst, 128u);
                out->texture_crcs[out->texture_count] = twd_crc64(0ULL, dst);
                out->texture_count++;
                pos += (size_t)inner_blk;
                continue;
            }
        }
        /* Fallback fixed T3MeshTexture record: optional type (4B) + Handle CRC64 (8B) + optional inline blocked name */
        size_t rem_items = (size_t)(cnt - i);
        size_t stride = (blk_len - pos) / rem_items;
        if (stride >= 12u) {
            uint64_t hcrc = dm_rd_u64(blk + pos + 4u);
            out->texture_crcs[out->texture_count] = hcrc;
            if (stride >= 20u) {
                uint32_t nblk = dm_rd_u32(blk + pos + 12u);
                uint32_t nlen = dm_rd_u32(blk + pos + 16u);
                if (nblk >= 8u && nblk <= stride - 12u && nlen == nblk - 8u) {
                    dm_read_string(blk + pos + 16u, (size_t)nblk - 4u,
                                   out->textures[out->texture_count], 128u);
                }
            }
            out->texture_count++;
            pos += stride;
        } else {
            break;
        }
    }
}

static void dm_parse_materials_block(const uint8_t *blk, size_t blk_len, twd_d3dmesh_t *out) {
    if (!blk || blk_len < 4u || !out) return;
    uint32_t cnt = dm_rd_u32(blk);
    if (cnt == 0u || cnt > 256u) return;
    size_t pos = 4u;
    for (uint32_t i = 0u; i < cnt && out->material_count < TWD_D3DMESH_MAX_MATERIALS && pos < blk_len; ++i) {
        if (pos + 8u <= blk_len) {
            uint32_t inner_blk = dm_rd_u32(blk + pos);
            uint32_t slen = dm_rd_u32(blk + pos + 4u);
            if (inner_blk >= 8u && (size_t)inner_blk <= blk_len - pos && slen == inner_blk - 8u) {
                dm_read_string(blk + pos + 4u, (size_t)inner_blk - 4u,
                               out->materials[out->material_count], 128u);
                out->material_count++;
                pos += (size_t)inner_blk;
                continue;
            }
        }
        size_t rem_items = (size_t)(cnt - i);
        size_t stride = (blk_len - pos) / rem_items;
        if (stride >= 16u) {
            uint32_t mi = out->material_count;
            if (stride >= 76u) {
                out->material_crcs[mi] = dm_rd_u64(blk + pos + 4u);
                out->material_base_crcs[mi] = dm_rd_u64(blk + pos + 12u);
            } else {
                uint32_t mblk = dm_rd_u32(blk + pos + 8u);
                uint32_t mlen = dm_rd_u32(blk + pos + 12u);
                if (mblk >= 8u && mblk <= stride - 8u && mlen == mblk - 8u) {
                    dm_read_string(blk + pos + 12u, (size_t)mblk - 4u,
                                   out->materials[mi], 128u);
                    out->material_crcs[mi] = twd_crc64(0ULL, out->materials[mi]);
                }
            }
            out->material_count++;
            pos += stride;
        } else {
            break;
        }
    }
}

static int dm_read_gfx_buffer(const uint8_t *buf, size_t limit, size_t *cursor,
                              uint32_t *out_count, uint32_t *out_stride,
                              uint8_t **out_bytes, size_t *out_byte_size) {
    if (*cursor + 8u > limit) return -1;
    int32_t num = dm_rd_i32(buf + *cursor + 0u);
    int32_t stride = dm_rd_i32(buf + *cursor + 4u);
    *cursor += 8u;
    if (num < 0 || stride < 0) return -1;
    if (num > 0 && stride > 0) {
        if ((size_t)num > (limit - *cursor) / (size_t)stride) return -1;
        size_t total = (size_t)num * (size_t)stride;
        uint8_t *copy = (uint8_t *)malloc(total);
        if (!copy) return -1;
        memcpy(copy, buf + *cursor, total);
        *cursor += total;
        *out_count = (uint32_t)num;
        *out_stride = (uint32_t)stride;
        *out_bytes = copy;
        *out_byte_size = total;
    } else {
        *out_count = 0u;
        *out_stride = (uint32_t)stride;
        *out_bytes = NULL;
        *out_byte_size = 0u;
    }
    return 0;
}

void twd_d3dmesh_free(twd_d3dmesh_t *mesh) {
    if (!mesh) return;
    free(mesh->batches);
    free(mesh->vertex_data);
    free(mesh->index_data);
    free(mesh->bone_crcs);
    free(mesh->bone_inv_bind);
    free(mesh->blend_indices);
    free(mesh->blend_weights);
    free(mesh->normals);
    free(mesh->tangents);
    memset(mesh, 0, sizeof(*mesh));
}

int twd_d3dmesh_parse_memory(const void *data, size_t size, twd_d3dmesh_t *out) {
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

    /* mName (blocked String) */
    size_t bs = 0u, be = 0u;
    if (dm_read_block(buf, limit, &pos, &bs, &be) != 0) return -1;
    dm_read_string(buf + bs, be - bs, out->name, sizeof(out->name));

    /* mVersion (i32), mbHasProps (bool), mLightmapGlobalScale (f32), mLightmapTexCoordVersion (i32), mLODParamCRC (u64) */
    if (pos + 21u > limit) return -1;
    out->version = dm_rd_i32(buf + pos);
    pos += 4u;
    pos += 1u; /* mbHasProps */
    out->lightmap_scale = dm_rd_f32(buf + pos);
    pos += 4u + 4u; /* lightmap_scale + lightmap_uv_ver */
    out->lod_param_crc = dm_rd_u64(buf + pos);
    pos += 8u;

    /* Optional deprecated count + block (>= v19) & CP block (>= v52) */
    size_t saved_after_header = pos;
    int sequential_ok = 1;
    if (out->version >= 19) {
        if (pos + 4u > limit) {
            sequential_ok = 0;
        } else {
            uint32_t dep_cnt = dm_rd_u32(buf + pos);
            pos += 4u;
            if (dep_cnt > 0u) {
                if (dm_read_block(buf, limit, &pos, NULL, NULL) != 0) {
                    sequential_ok = 0;
                }
            }
        }
    }
    if (sequential_ok && out->version >= 52) {
        if (pos + 1u > limit) {
            sequential_ok = 0;
        } else {
            uint8_t has_cp = buf[pos++];
            if (has_cp) {
                if (dm_read_block(buf, limit, &pos, NULL, NULL) != 0) {
                    sequential_ok = 0;
                }
            }
        }
    }

    /* mMeshData MetaBlock (fall back to locating exact-to-end mMeshData on retail meshes with internal resources) */
    size_t md_start = 0u, md_end = 0u;
    if (!sequential_ok || dm_read_block(buf, limit, &pos, &md_start, &md_end) != 0) {
        int found_md = 0;
        if (saved_after_header < limit && limit - saved_after_header >= 32u) {
            for (size_t k = saved_after_header; k + 16u <= limit; ++k) {
                uint32_t cand_sz = dm_rd_u32(buf + k);
                if (cand_sz >= 32u && (size_t)cand_sz == limit - k) {
                    uint32_t inner_sz = dm_rd_u32(buf + k + 4u);
                    uint32_t inner_cnt = dm_rd_u32(buf + k + 8u);
                    if (inner_sz >= 8u && inner_sz <= cand_sz - 4u && inner_cnt <= 32u) {
                        md_start = k + 4u;
                        md_end = k + (size_t)cand_sz;
                        found_md = 1;
                        break;
                    }
                }
            }
        }
        if (!found_md) return -1;
    }
    size_t mp = md_start;

    /* mLODs (blocked DCArray<T3MeshLOD>) */
    size_t lods_s = 0u, lods_e = 0u;
    if (dm_read_block(buf, md_end, &mp, &lods_s, &lods_e) != 0) return -1;
    if (lods_e - lods_s >= 4u) {
        uint32_t lod_cnt = dm_rd_u32(buf + lods_s);
        out->lod_count = lod_cnt;
        size_t lp = lods_s + 4u;
        if (lod_cnt > 0u) {
            /* Parse LOD 0: mBatches[0], mBatches[1], mVertexStreams, bbox(24B), bsphere(16B),
               mEndianType(4B), posScale(12B), posWScale(12B), posOffset(12B), area(4B), keyBase(4B), vertCount(4B), flags(4B) */
            size_t b0_s = 0u, b0_e = 0u;
            if (dm_read_block(buf, lods_e, &lp, &b0_s, &b0_e) == 0 && b0_e - b0_s >= 4u) {
                uint32_t bc = dm_rd_u32(buf + b0_s);
                size_t bpay = (b0_e - b0_s) - 4u;
                if (bc > 0u && bc <= 1024u && bpay >= (size_t)bc * 20u) {
                    size_t stride = bpay / (size_t)bc;
                    out->batches = (twd_d3dmesh_batch_t *)calloc((size_t)bc, sizeof(twd_d3dmesh_batch_t));
                    if (!out->batches) return -1;
                    for (uint32_t bi = 0u; bi < bc; ++bi) {
                        const uint8_t *bp = buf + b0_s + 4u + (size_t)bi * stride;
                        if (stride >= 84u) {
                            /* Retail v55 T3MeshBatch (88B): bbox(24B) + bsphere(24B) + min/maxVert(8B) + base/start/prims/indices/unk/unk/matIdx */
                            out->batches[bi].base_index = dm_rd_u32(bp + 56u);
                            out->batches[bi].start_index = dm_rd_u32(bp + 60u);
                            out->batches[bi].num_primitives = dm_rd_u32(bp + 64u);
                            out->batches[bi].num_indices = dm_rd_u32(bp + 68u);
                            out->batches[bi].material_index = dm_rd_i32(bp + 80u);
                        } else if (stride >= 76u) {
                            out->batches[bi].base_index = dm_rd_u32(bp + 52u);
                            out->batches[bi].start_index = dm_rd_u32(bp + 56u);
                            out->batches[bi].num_primitives = dm_rd_u32(bp + 60u);
                            out->batches[bi].num_indices = dm_rd_u32(bp + 64u);
                            out->batches[bi].material_index = dm_rd_i32(bp + 72u);
                        } else {
                            out->batches[bi].base_index = dm_rd_u32(bp + 0u);
                            out->batches[bi].start_index = dm_rd_u32(bp + 4u);
                            out->batches[bi].num_primitives = dm_rd_u32(bp + 8u);
                            out->batches[bi].num_indices = dm_rd_u32(bp + 12u);
                            out->batches[bi].material_index = (stride >= 24u) ? dm_rd_i32(bp + 16u) : 0;
                        }
                    }
                    out->batch_count = bc;
                }
            }
            /* Skip mBatches[1] */
            (void)dm_read_block(buf, lods_e, &lp, NULL, NULL);
            if (lp + 92u <= lods_e) {
                out->vertex_stream_mask = dm_rd_u32(buf + lp);
                lp += 4u;
                for (int k = 0; k < 6; ++k) out->bbox_minmax[k] = dm_rd_f32(buf + lp + (size_t)k * 4u);
                lp += 24u;
                for (int k = 0; k < 4; ++k) out->bsphere_xyzr[k] = dm_rd_f32(buf + lp + (size_t)k * 4u);
                lp += 16u;
                lp += 4u; /* endianType */
                for (int k = 0; k < 3; ++k) out->pos_scale[k] = dm_rd_f32(buf + lp + (size_t)k * 4u);
                lp += 12u;
                for (int k = 0; k < 3; ++k) out->pos_w_scale[k] = dm_rd_f32(buf + lp + (size_t)k * 4u);
                lp += 12u; /* posWScale */
                for (int k = 0; k < 3; ++k) out->pos_offset[k] = dm_rd_f32(buf + lp + (size_t)k * 4u);
                lp += 12u;
                lp += 8u; /* lightmap area + prop key base */
                out->vertex_count = dm_rd_u32(buf + lp);
                lp += 8u; /* vertex_count + flags */
                /* Derive a conservative bounding sphere from AABB if retail bsphere fields are shifted or invalid. */
                if (out->bbox_minmax[3] >= out->bbox_minmax[0] &&
                    out->bbox_minmax[4] >= out->bbox_minmax[1] &&
                    out->bbox_minmax[5] >= out->bbox_minmax[2]) {
                    float cx = 0.5f * (out->bbox_minmax[0] + out->bbox_minmax[3]);
                    float cy = 0.5f * (out->bbox_minmax[1] + out->bbox_minmax[4]);
                    float cz = 0.5f * (out->bbox_minmax[2] + out->bbox_minmax[5]);
                    float hx = 0.5f * (out->bbox_minmax[3] - out->bbox_minmax[0]);
                    float hy = 0.5f * (out->bbox_minmax[4] - out->bbox_minmax[1]);
                    float hz = 0.5f * (out->bbox_minmax[5] - out->bbox_minmax[2]);
                    float rad = sqrtf(hx * hx + hy * hy + hz * hz);
                    if (rad > 0.0f) {
                        out->bsphere_xyzr[0] = cx;
                        out->bsphere_xyzr[1] = cy;
                        out->bsphere_xyzr[2] = cz;
                        out->bsphere_xyzr[3] = rad;
                    }
                }
            }
        }
    }

    /* Parse mTextures, mMaterials, and mBones (ci == 3); skip mMaterialOverrides, mLocalTransforms, mMaterialRequirements */
    for (int ci = 0; ci < 6; ++ci) {
        size_t c_s = 0u, c_e = 0u;
        if (dm_read_block(buf, md_end, &mp, &c_s, &c_e) != 0) {
            twd_d3dmesh_free(out);
            return -1;
        }
        if (ci == 0) {
            dm_parse_textures_block(buf + c_s, c_e - c_s, out);
        } else if (ci == 1) {
            dm_parse_materials_block(buf + c_s, c_e - c_s, out);
        } else if (ci == 3 && c_e - c_s >= 4u) {
            uint32_t bcnt = dm_rd_u32(buf + c_s);
            if (bcnt > 0u && bcnt <= TWD_SKEL_MAX_BONES && c_e - c_s == 4u + (size_t)bcnt * 56u) {
                out->bone_crcs = (uint64_t *)calloc((size_t)bcnt, sizeof(uint64_t));
                if (out->bone_crcs) {
                    for (uint32_t bi = 0u; bi < bcnt; ++bi) {
                        out->bone_crcs[bi] = dm_rd_u64(buf + c_s + 4u + (size_t)bi * 56u);
                    }
                    out->bone_count = bcnt;
                }
            }
        }
    }

    /* Resolve per-material diffuse, normal, ink, and detail CRCs from mInternalResources (saved_after_header .. md_start) */
    if (saved_after_header < md_start && md_start - saved_after_header >= 24u) {
        static const uint64_t k_diff_keys[3] = {
            0x8648fa82d1dbee1aULL, /* "Material - Diffuse Texture" */
            0xa6d9cf9425366f5fULL, /* "Diffuse Texture" */
            0xb38c7b2d005540eeULL  /* "Base Texture" */
        };
        static const uint64_t k_sky_tex_key = 0x0f44474aa20aa156ULL;
        static const uint64_t k_norm_key = 0x1e3f6b9f2550389dULL;   /* "Material - Normal Map Texture" */
        static const uint64_t k_norm_fb_key = 0x7498a5f1b80ad419ULL;
        static const uint64_t k_ink_key = 0xff787a61eac8a5b5ULL;    /* "Material - Ink Texture" */
        static const uint64_t k_detail_key = 0x4930b970a7fd511fULL; /* "Material - Detail Texture" */
        size_t irp = saved_after_header;
        uint32_t ir_cnt = dm_rd_u32(buf + irp);
        irp += 4u;
        if (ir_cnt > 0u && ir_cnt <= 256u && out->material_count > 0u) {
            for (uint32_t ii = 0u; ii < ir_cnt && irp + 20u <= md_start; ++ii) {
                uint64_t sym = dm_rd_u64(buf + irp);
                uint32_t bsz = dm_rd_u32(buf + irp + 16u);
                if (bsz < 4u) break;
                size_t pay_s = irp + 20u;
                size_t pay_e = (bsz <= md_start - (irp + 16u)) ? (irp + 16u + (size_t)bsz) : md_start;
                uint64_t diff_tex = 0ULL;
                uint64_t sky_fb = 0ULL;
                uint64_t norm_tex = 0ULL;
                uint64_t norm_fb = 0ULL;
                uint64_t ink_tex = 0ULL;
                uint64_t det_tex = 0ULL;
                if (pay_s + 16u <= pay_e) {
                    for (size_t si = pay_s; si + 16u <= pay_e; ++si) {
                        uint64_t kcrc = dm_rd_u64(buf + si);
                        uint64_t v = dm_rd_u64(buf + si + 8u);
                        if (v == 0ULL || v == 0xffffffffffffffffULL) continue;
                        if (diff_tex == 0ULL &&
                            (kcrc == k_diff_keys[0] || kcrc == k_diff_keys[1] || kcrc == k_diff_keys[2])) {
                            diff_tex = v;
                        } else if (sky_fb == 0ULL && kcrc == k_sky_tex_key) {
                            sky_fb = v;
                        } else if (norm_tex == 0ULL && kcrc == k_norm_key) {
                            norm_tex = v;
                        } else if (norm_fb == 0ULL && kcrc == k_norm_fb_key) {
                            norm_fb = v;
                        } else if (ink_tex == 0ULL && kcrc == k_ink_key) {
                            ink_tex = v;
                        } else if (det_tex == 0ULL && kcrc == k_detail_key) {
                            det_tex = v;
                        }
                    }
                }
                if (diff_tex == 0ULL) diff_tex = sky_fb;
                if (norm_tex == 0ULL) norm_tex = norm_fb;
                if (diff_tex != 0ULL || norm_tex != 0ULL || ink_tex != 0ULL || det_tex != 0ULL) {
                    for (uint32_t mi = 0u; mi < out->material_count && mi < TWD_D3DMESH_MAX_TEXTURES; ++mi) {
                        if (out->material_crcs[mi] == sym || out->material_base_crcs[mi] == sym) {
                            if (diff_tex != 0ULL) out->texture_crcs[mi] = diff_tex;
                            if (norm_tex != 0ULL) out->normal_crcs[mi] = norm_tex;
                            if (ink_tex != 0ULL) out->ink_crcs[mi] = ink_tex;
                            if (det_tex != 0ULL) out->detail_crcs[mi] = det_tex;
                            if (mi + 1u > out->texture_count) out->texture_count = mi + 1u;
                        }
                    }
                }
                irp = pay_e;
            }
        }
        if (out->texture_count == 0u) {
            size_t scan_end = md_start - 16u;
            for (size_t si = saved_after_header; si <= scan_end && out->texture_count < TWD_D3DMESH_MAX_TEXTURES; ++si) {
                uint64_t kcrc = dm_rd_u64(buf + si);
                if (kcrc != k_diff_keys[0] && kcrc != k_diff_keys[1] &&
                    kcrc != k_diff_keys[2] && kcrc != k_sky_tex_key) continue;
                uint64_t tcrc = dm_rd_u64(buf + si + 8u);
                if (tcrc != 0ULL && tcrc != 0xffffffffffffffffULL) {
                    int dup = 0;
                    for (uint32_t ti = 0u; ti < out->texture_count; ++ti) {
                        if (out->texture_crcs[ti] == tcrc) { dup = 1; break; }
                    }
                    if (!dup) {
                        out->texture_crcs[out->texture_count] = tcrc;
                        out->texture_count++;
                    }
                }
            }
        }
        /* Also populate normal/ink/detail fallback for single-material meshes when material CRC didn't match mInternalResources sym */
        if (out->material_count <= 1u || (out->normal_crcs[0] == 0ULL && out->ink_crcs[0] == 0ULL)) {
            size_t scan_end = md_start - 16u;
            for (size_t si = saved_after_header; si <= scan_end; ++si) {
                uint64_t kcrc = dm_rd_u64(buf + si);
                uint64_t tcrc = dm_rd_u64(buf + si + 8u);
                if (tcrc == 0ULL || tcrc == 0xffffffffffffffffULL) continue;
                if (out->normal_crcs[0] == 0ULL && kcrc == k_norm_key) out->normal_crcs[0] = tcrc;
                else if (out->ink_crcs[0] == 0ULL && kcrc == k_ink_key) out->ink_crcs[0] = tcrc;
                else if (out->detail_crcs[0] == 0ULL && kcrc == k_detail_key) out->detail_crcs[0] = tcrc;
            }
        }
    }
    /* Optional mVertexStreams DCArray or uint32 */
    if (mp + 4u <= md_end) {
        uint32_t probe = dm_rd_u32(buf + mp);
        if (probe >= 4u && probe <= md_end - mp) {
            mp += (size_t)probe;
        } else {
            mp += 4u;
        }
    }

    /* Retail MSV6 T3MeshData stores bbox/bsphere/posScale/posOffset + async T3GFXBuffer tail */
    if (ms.async_size > 0u &&
        ms.payload_offset + ms.default_size + ms.debug_size + ms.async_size <= size) {
        if (mp + 84u <= md_end) {
            float sx = dm_rd_f32(buf + mp + 48u);
            float sy = dm_rd_f32(buf + mp + 52u);
            float ox = dm_rd_f32(buf + mp + 72u);
            float oy = dm_rd_f32(buf + mp + 76u);
            if (fabsf(sx) > 1e-6f || fabsf(sy) > 1e-6f || fabsf(ox) > 1e-6f || fabsf(oy) > 1e-6f) {
                for (int k = 0; k < 6; ++k) out->bbox_minmax[k] = dm_rd_f32(buf + mp + (size_t)k * 4u);
                for (int k = 0; k < 3; ++k) out->pos_scale[k] = dm_rd_f32(buf + mp + 48u + (size_t)k * 4u);
                for (int k = 0; k < 3; ++k) out->pos_w_scale[k] = dm_rd_f32(buf + mp + 60u + (size_t)k * 4u);
                for (int k = 0; k < 3; ++k) out->pos_offset[k] = dm_rd_f32(buf + mp + 72u + (size_t)k * 4u);
            }
        }
        const uint8_t *async_ptr = buf + ms.payload_offset + (size_t)ms.default_size + (size_t)ms.debug_size;
        for (uint32_t nb = 16u; nb >= 2u; --nb) {
            size_t tbl_bytes = (size_t)nb * 20u;
            if (tbl_bytes > limit - md_start) continue;
            const uint8_t *tbl = buf + limit - tbl_bytes;
            size_t sum_async = 0u;
            int table_ok = 1;
            int ib_idx = -1, vb_pos_idx = -1, vb_uv_idx = -1;
            int vb_bw_idx = -1, vb_bi_idx = -1, vb_norm_idx = -1, vb_tan_idx = -1;
            uint32_t vb_pos_fmt = 0u;
            uint32_t vb_uv_fmt = 0u;
            uint32_t vb_uv_stride = 0u;
            size_t offsets[16];
            for (uint32_t bi = 0u; bi < nb; ++bi) {
                const uint8_t *e = tbl + (size_t)bi * 20u;
                uint32_t endian = dm_rd_u32(e + 0u);
                uint32_t fmt = dm_rd_u32(e + 4u);
                uint32_t usage = dm_rd_u32(e + 8u);
                uint32_t cnt = dm_rd_u32(e + 12u);
                uint32_t stride = dm_rd_u32(e + 16u);
                if (endian > 4u || cnt == 0u || cnt > 2000000u || stride == 0u || stride > 256u) {
                    table_ok = 0;
                    break;
                }
                offsets[bi] = sum_async;
                if ((size_t)cnt > ((size_t)ms.async_size - sum_async) / (size_t)stride) {
                    table_ok = 0;
                    break;
                }
                sum_async += (size_t)cnt * (size_t)stride;
                if ((stride == 2u || stride == 4u) && (fmt == 16u || fmt == 17u || usage == 2u || usage == 10u)) {
                    if (ib_idx < 0 || usage == 2u) ib_idx = (int)bi;
                } else if (ib_idx >= 0 && vb_pos_idx < 0 &&
                           ((stride >= 8u && fmt == 26u) ||
                            (stride == 4u && fmt == 41u) ||
                            (stride == 12u && fmt == 0u && usage == 41u))) {
                    vb_pos_idx = (int)bi;
                    vb_pos_fmt = fmt;
                } else if (ib_idx >= 0 && vb_bw_idx < 0 && out->bone_count > 0u &&
                           (int)bi != vb_pos_idx && stride == 4u && fmt == 41u) {
                    vb_bw_idx = (int)bi;
                } else if (ib_idx >= 0 && vb_bi_idx < 0 && out->bone_count > 0u &&
                           stride == 4u && fmt == 32u) {
                    vb_bi_idx = (int)bi;
                } else if (ib_idx >= 0 && vb_norm_idx < 0 &&
                           stride == 4u && (fmt == 37u || (fmt == 0u && usage == 41u))) {
                    vb_norm_idx = (int)bi;
                } else if (ib_idx >= 0 && vb_norm_idx >= 0 && vb_tan_idx < 0 &&
                           stride == 4u && (fmt == 37u || (fmt == 0u && usage == 41u))) {
                    vb_tan_idx = (int)bi;
                } else if (ib_idx >= 0 && vb_uv_idx < 0 &&
                           ((stride == 4u && fmt == 24u) ||
                            (stride == 8u && fmt == 2u && usage == 9u))) {
                    vb_uv_idx = (int)bi;
                    vb_uv_fmt = fmt;
                    vb_uv_stride = stride;
                }
            }
            if (table_ok && sum_async == (size_t)ms.async_size && ib_idx >= 0 && vb_pos_idx >= 0) {
                const uint8_t *ie = tbl + (size_t)ib_idx * 20u;
                uint32_t icnt = dm_rd_u32(ie + 12u);
                uint32_t istr = dm_rd_u32(ie + 16u);
                size_t ibytes = (size_t)icnt * (size_t)istr;
                out->index_data = (uint8_t *)malloc(ibytes);
                if (!out->index_data) { twd_d3dmesh_free(out); return -1; }
                memcpy(out->index_data, async_ptr + offsets[ib_idx], ibytes);
                out->index_count = icnt;
                out->index_stride = istr;
                out->index_bytes = ibytes;

                const uint8_t *ve = tbl + (size_t)vb_pos_idx * 20u;
                uint32_t vcnt = dm_rd_u32(ve + 12u);
                uint32_t vstr = dm_rd_u32(ve + 16u);
                const uint8_t *vsrc = async_ptr + offsets[vb_pos_idx];
                const uint8_t *uvsrc = NULL;
                if (vb_uv_idx >= 0 && dm_rd_u32(tbl + (size_t)vb_uv_idx * 20u + 12u) == vcnt) {
                    uvsrc = async_ptr + offsets[vb_uv_idx];
                }
                uint32_t out_stride = uvsrc ? 20u : 12u;
                size_t vbytes = (size_t)vcnt * (size_t)out_stride;
                out->vertex_data = (uint8_t *)calloc(1u, vbytes);
                if (!out->vertex_data) { twd_d3dmesh_free(out); return -1; }
                float ps[3];
                float pws[3];
                float po[3];
                ps[0] = out->pos_scale[0]; ps[1] = out->pos_scale[1]; ps[2] = out->pos_scale[2];
                pws[0] = out->pos_w_scale[0]; pws[1] = out->pos_w_scale[1]; pws[2] = out->pos_w_scale[2];
                po[0] = out->pos_offset[0]; po[1] = out->pos_offset[1]; po[2] = out->pos_offset[2];
                if (fabsf(ps[0]) < 1e-6f && fabsf(ps[1]) < 1e-6f && fabsf(ps[2]) < 1e-6f) {
                    ps[0] = 1.0f; ps[1] = 1.0f; ps[2] = 1.0f;
                }
                for (uint32_t vi = 0u; vi < vcnt; ++vi) {
                    const uint8_t *vp = vsrc + (size_t)vi * (size_t)vstr;
                    uint8_t *dst = out->vertex_data + (size_t)vi * (size_t)out_stride;
                    if (vb_pos_fmt == 0u) {
                        memcpy(dst, vp, 12u);
                    } else if (vb_pos_fmt == 41u) {
                        uint32_t p32 = dm_rd_u32(vp);
                        float q[3];
                        q[0] = (float)(p32 & 0x3ffu) / 1023.0f;
                        q[1] = (float)((p32 >> 10u) & 0x3ffu) / 1023.0f;
                        q[2] = (float)((p32 >> 20u) & 0x3ffu) / 1023.0f;
                        float w = (float)((p32 >> 30u) & 0x3u);
                        for (int k = 0; k < 3; ++k) {
                            float fv = q[k] * ps[k] + w * pws[k] + po[k];
                            uint32_t bits = 0u;
                            memcpy(&bits, &fv, sizeof(bits));
                            dst[k * 4 + 0] = (uint8_t)(bits & 0xffu);
                            dst[k * 4 + 1] = (uint8_t)((bits >> 8u) & 0xffu);
                            dst[k * 4 + 2] = (uint8_t)((bits >> 16u) & 0xffu);
                            dst[k * 4 + 3] = (uint8_t)((bits >> 24u) & 0xffu);
                        }
                    } else {
                        for (int k = 0; k < 3; ++k) {
                            float fv = ((float)dm_rd_u16(vp + (size_t)k * 2u) / 65535.0f) * ps[k] + po[k];
                            uint32_t bits = 0u;
                            memcpy(&bits, &fv, sizeof(bits));
                            dst[k * 4 + 0] = (uint8_t)(bits & 0xffu);
                            dst[k * 4 + 1] = (uint8_t)((bits >> 8u) & 0xffu);
                            dst[k * 4 + 2] = (uint8_t)((bits >> 16u) & 0xffu);
                            dst[k * 4 + 3] = (uint8_t)((bits >> 24u) & 0xffu);
                        }
                    }
                    if (uvsrc) {
                        const uint8_t *up = uvsrc + (size_t)vi * (size_t)vb_uv_stride;
                        if (vb_uv_fmt == 2u) {
                            memcpy(dst + 12u, up, 8u);
                        } else {
                            for (int k = 0; k < 2; ++k) {
                                float uvf = (float)dm_rd_u16(up + (size_t)k * 2u) / 65535.0f;
                                uint32_t bits = 0u;
                                memcpy(&bits, &uvf, sizeof(bits));
                                dst[12 + k * 4 + 0] = (uint8_t)(bits & 0xffu);
                                dst[12 + k * 4 + 1] = (uint8_t)((bits >> 8u) & 0xffu);
                                dst[12 + k * 4 + 2] = (uint8_t)((bits >> 16u) & 0xffu);
                                dst[12 + k * 4 + 3] = (uint8_t)((bits >> 24u) & 0xffu);
                            }
                        }
                    }
                }
                out->ib_or_vb_verts = vcnt;
                out->vertex_count = vcnt;
                if (vb_bi_idx >= 0 && dm_rd_u32(tbl + (size_t)vb_bi_idx * 20u + 12u) == vcnt) {
                    out->blend_indices = (uint8_t *)malloc((size_t)vcnt * 4u);
                    if (out->blend_indices) {
                        memcpy(out->blend_indices, async_ptr + offsets[vb_bi_idx], (size_t)vcnt * 4u);
                    }
                }
                if (vb_bw_idx >= 0 && dm_rd_u32(tbl + (size_t)vb_bw_idx * 20u + 12u) == vcnt) {
                    out->blend_weights = (uint32_t *)malloc((size_t)vcnt * sizeof(uint32_t));
                    if (out->blend_weights) {
                        const uint8_t *bwsrc = async_ptr + offsets[vb_bw_idx];
                        for (uint32_t vi = 0u; vi < vcnt; ++vi) {
                            out->blend_weights[vi] = dm_rd_u32(bwsrc + (size_t)vi * 4u);
                        }
                    }
                }
                if (vb_norm_idx >= 0 && dm_rd_u32(tbl + (size_t)vb_norm_idx * 20u + 12u) == vcnt) {
                    out->normals = (int8_t *)malloc((size_t)vcnt * 4u);
                    if (out->normals) {
                        memcpy(out->normals, async_ptr + offsets[vb_norm_idx], (size_t)vcnt * 4u);
                    }
                }
                if (vb_tan_idx >= 0 && dm_rd_u32(tbl + (size_t)vb_tan_idx * 20u + 12u) == vcnt) {
                    out->tangents = (int8_t *)malloc((size_t)vcnt * 4u);
                    if (out->tangents) {
                        memcpy(out->tangents, async_ptr + offsets[vb_tan_idx], (size_t)vcnt * 4u);
                    }
                }
                out->vertex_stride = out_stride;
                out->vertex_bytes = vbytes;
                return 0;
            }
        }
    }

    /* TexCoord UV bounds array: count + count * (i32 + 4*f32 = 20B) */
    if (mp + 4u <= md_end) {
        uint32_t uv_cnt = dm_rd_u32(buf + mp);
        mp += 4u;
        if (uv_cnt <= 8u && (size_t)uv_cnt * 20u <= md_end - mp) {
            mp += (size_t)uv_cnt * 20u;
        }
    }

    /* Vertex States count + first VertexState index/vertex T3GFXBuffers */
    if (mp + 4u <= md_end) {
        int32_t vs_cnt = dm_rd_i32(buf + mp);
        mp += 4u;
        if (vs_cnt > 0 && mp < md_end) {
            /* VertexState header (positionFmt, weightFmt, normalFmt, streams, normalCnt, weightOff, vertSize, weightSize = 32B) */
            if (mp + 32u <= md_end) {
                mp += 32u;
                /* Index T3GFXBuffer + Vertex T3GFXBuffer */
                if (dm_read_gfx_buffer(buf, md_end, &mp,
                                       &out->index_count, &out->index_stride,
                                       &out->index_data, &out->index_bytes) != 0 ||
                    dm_read_gfx_buffer(buf, md_end, &mp,
                                       &out->ib_or_vb_verts, &out->vertex_stride,
                                       &out->vertex_data, &out->vertex_bytes) != 0) {
                    twd_d3dmesh_free(out);
                    return -1;
                }
                if (out->vertex_count == 0u) out->vertex_count = out->ib_or_vb_verts;
            }
        }
    }

    return 0;
}

static uint32_t dm_read_index(const twd_d3dmesh_t *mesh, uint32_t elem, uint32_t vcnt) {
    size_t ioff = (size_t)elem * (size_t)mesh->index_stride;
    uint32_t idx = (mesh->index_stride == 2u)
        ? (uint32_t)dm_rd_u16(mesh->index_data + ioff)
        : dm_rd_u32(mesh->index_data + ioff);
    return (idx < vcnt) ? idx : 0u;
}

static void dm_read_uv(const uint8_t *vp, uint32_t stride, float *out_u, float *out_v) {
    if (stride >= 32u) {
        *out_u = dm_rd_f32(vp + 24u);
        *out_v = dm_rd_f32(vp + 28u);
    } else if (stride >= 20u) {
        *out_u = dm_rd_f32(vp + 12u);
        *out_v = dm_rd_f32(vp + 16u);
    } else {
        *out_u = 0.0f;
        *out_v = 0.0f;
    }
}

static void dm_unpack_blend_weights(uint32_t u, float w_out[4]) {
    float wrx = (float)(u & 0x3ffu) / 1023.0f;
    float wry = (float)((u >> 10u) & 0x3ffu) / 1023.0f;
    float wrz = (float)((u >> 20u) & 0x3ffu) / 1023.0f;
    float wrw = (float)((u >> 30u) & 0x3u) / 3.0f;
    w_out[1] = (wrx * 0.25f + wrw * 0.75f) * 0.5f;
    w_out[2] = wry * 0.3334f;
    w_out[3] = wrz * 0.25f;
    w_out[0] = 1.0f - (w_out[1] + w_out[2] + w_out[3]);
    if (w_out[0] < 0.0f) w_out[0] = 0.0f;
}

static void dm_norm3(float v[3]) {
    float l2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    if (l2 > 1e-12f) {
        float inv = 1.0f / sqrtf(l2);
        v[0] *= inv;
        v[1] *= inv;
        v[2] *= inv;
    } else {
        v[0] = 0.0f;
        v[1] = 1.0f;
        v[2] = 0.0f;
    }
}

static void dm_eval_scene_color_fog(
    const twd_gfx_scene_env_t *env,
    float nx, float ny, float nz, float cam_dist,
    const uint8_t base_rgba[4], uint8_t out_rgba[4]) {
    float lr = 1.0f, lg = 1.0f, lb = 1.0f;
    if (!env->unlit) {
        float lx = env->light_dir[0], ly = env->light_dir[1], lz = env->light_dir[2];
        float ndotl = nx * lx + ny * ly + nz * lz;
        if (ndotl < 0.0f) ndotl = 0.0f;
        float hemi = ny * 0.5f + 0.5f;
        if (hemi < 0.0f) hemi = 0.0f;
        if (hemi > 1.0f) hemi = 1.0f;
        float ar = env->ambient_ground[0] + (env->ambient_sky[0] - env->ambient_ground[0]) * hemi;
        float ag = env->ambient_ground[1] + (env->ambient_sky[1] - env->ambient_ground[1]) * hemi;
        float ab = env->ambient_ground[2] + (env->ambient_sky[2] - env->ambient_ground[2]) * hemi;
        lr = ar + env->light_color[0] * ndotl;
        lg = ag + env->light_color[1] * ndotl;
        lb = ab + env->light_color[2] * ndotl;
        if (lr < 0.05f) lr = 0.05f;
        if (lg < 0.05f) lg = 0.05f;
        if (lb < 0.05f) lb = 0.05f;
        if (lr > 1.25f) lr = 1.25f;
        if (lg > 1.25f) lg = 1.25f;
        if (lb > 1.25f) lb = 1.25f;
    }
    float cr = ((float)base_rgba[0] / 255.0f) * lr;
    float cg = ((float)base_rgba[1] / 255.0f) * lg;
    float cb = ((float)base_rgba[2] / 255.0f) * lb;
    if (env->fog_max_opacity > 0.0001f) {
        float d = cam_dist - env->fog_start;
        if (d < 0.0f) d = 0.0f;
        float ff = 0.0f;
        if (env->fog_density > 0.0001f) {
            ff = 1.0f - expf(-env->fog_density * d);
        } else {
            float span = env->fog_end - env->fog_start;
            if (span < 0.001f) span = 0.001f;
            ff = d / span;
        }
        if (ff < 0.0f) ff = 0.0f;
        if (ff > 1.0f) ff = 1.0f;
        float eff_max = env->unlit ? (env->fog_max_opacity * 0.35f) : env->fog_max_opacity;
        ff *= eff_max;
        cr = cr + (env->fog_color[0] - cr) * ff;
        cg = cg + (env->fog_color[1] - cg) * ff;
        cb = cb + (env->fog_color[2] - cb) * ff;
    }
    if (cr < 0.0f) cr = 0.0f;
    if (cg < 0.0f) cg = 0.0f;
    if (cb < 0.0f) cb = 0.0f;
    if (cr > 1.0f) cr = 1.0f;
    if (cg > 1.0f) cg = 1.0f;
    if (cb > 1.0f) cb = 1.0f;
    out_rgba[0] = (uint8_t)(cr * 255.0f + 0.5f);
    out_rgba[1] = (uint8_t)(cg * 255.0f + 0.5f);
    out_rgba[2] = (uint8_t)(cb * 255.0f + 0.5f);
    out_rgba[3] = base_rgba[3];
}

int twd_d3dmesh_upload_gfx(
    twd_gfx_device_t *dev, const twd_d3dmesh_t *mesh, twd_d3dmesh_gpu_t *out_gpu) {
    if (!dev || !mesh || !out_gpu) return -1;
    memset(out_gpu, 0, sizeof(*out_gpu));
    if (mesh->vertex_data && mesh->vertex_bytes > 0u) {
        out_gpu->vb = twd_gfx_buffer_create(dev, TWD_GFX_BUF_VERTEX, mesh->vertex_bytes, mesh->vertex_data);
        if (!out_gpu->vb) return -1;
    }
    if (mesh->index_data && mesh->index_bytes > 0u) {
        out_gpu->ib = twd_gfx_buffer_create(dev, TWD_GFX_BUF_INDEX, mesh->index_bytes, mesh->index_data);
        if (!out_gpu->ib) {
            twd_gfx_buffer_destroy(out_gpu->vb);
            out_gpu->vb = NULL;
            return -1;
        }
    }
    uint32_t vcnt = (mesh->vertex_stride >= 12u)
        ? (uint32_t)(mesh->vertex_bytes / mesh->vertex_stride) : 0u;
    if (vcnt > 0u && mesh->vertex_data) {
        twd_gfx_vertex3d_t *packed = (twd_gfx_vertex3d_t *)calloc(vcnt, sizeof(*packed));
        if (packed) {
            for (uint32_t vi = 0u; vi < vcnt; ++vi) {
                const uint8_t *vp = mesh->vertex_data + (size_t)vi * (size_t)mesh->vertex_stride;
                twd_gfx_vertex3d_t *dst = &packed[vi];
                dst->pos[0] = dm_rd_f32(vp + 0u);
                dst->pos[1] = dm_rd_f32(vp + 4u);
                dst->pos[2] = dm_rd_f32(vp + 8u);
                dm_read_uv(vp, mesh->vertex_stride, &dst->uv[0], &dst->uv[1]);
                if (mesh->normals) {
                    dst->normal[0] = (float)mesh->normals[(size_t)vi * 4u + 0u] / 127.0f;
                    dst->normal[1] = (float)mesh->normals[(size_t)vi * 4u + 1u] / 127.0f;
                    dst->normal[2] = (float)mesh->normals[(size_t)vi * 4u + 2u] / 127.0f;
                    dm_norm3(dst->normal);
                }
                if (mesh->tangents) {
                    dst->tangent[0] = (float)mesh->tangents[(size_t)vi * 4u + 0u] / 127.0f;
                    dst->tangent[1] = (float)mesh->tangents[(size_t)vi * 4u + 1u] / 127.0f;
                    dst->tangent[2] = (float)mesh->tangents[(size_t)vi * 4u + 2u] / 127.0f;
                    dm_norm3(dst->tangent);
                    dst->tangent[3] = (mesh->tangents[(size_t)vi * 4u + 3u] < 0) ? -1.0f : 1.0f;
                }
                if (mesh->blend_indices && mesh->blend_weights) {
                    memcpy(dst->bone_idx, &mesh->blend_indices[(size_t)vi * 4u], 4u);
                    dm_unpack_blend_weights(mesh->blend_weights[vi], dst->bone_weight);
                } else {
                    dst->bone_weight[0] = 1.0f;
                }
            }
            if (!mesh->normals && mesh->index_data &&
                (mesh->index_stride == 2u || mesh->index_stride == 4u) &&
                mesh->index_count >= 3u) {
                uint32_t tri_cnt = mesh->index_count / 3u;
                for (uint32_t t = 0u; t < tri_cnt; ++t) {
                    uint32_t i0 = dm_read_index(mesh, t * 3u + 0u, vcnt);
                    uint32_t i1 = dm_read_index(mesh, t * 3u + 1u, vcnt);
                    uint32_t i2 = dm_read_index(mesh, t * 3u + 2u, vcnt);
                    const float *p0 = packed[i0].pos;
                    const float *p1 = packed[i1].pos;
                    const float *p2 = packed[i2].pos;
                    float ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
                    float bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
                    float fn[3];
                    fn[0] = ay * bz - az * by;
                    fn[1] = az * bx - ax * bz;
                    fn[2] = ax * by - ay * bx;
                    uint32_t ids[3];
                    ids[0] = i0; ids[1] = i1; ids[2] = i2;
                    for (int k = 0; k < 3; ++k) {
                        packed[ids[k]].normal[0] += fn[0];
                        packed[ids[k]].normal[1] += fn[1];
                        packed[ids[k]].normal[2] += fn[2];
                    }
                }
                for (uint32_t vi = 0u; vi < vcnt; ++vi) {
                    dm_norm3(packed[vi].normal);
                }
            }
            if (!mesh->tangents) {
                if (mesh->index_data && (mesh->index_stride == 2u || mesh->index_stride == 4u) &&
                    mesh->index_count >= 3u) {
                    uint32_t tri_cnt = mesh->index_count / 3u;
                    for (uint32_t t = 0u; t < tri_cnt; ++t) {
                        uint32_t i0 = dm_read_index(mesh, t * 3u + 0u, vcnt);
                        uint32_t i1 = dm_read_index(mesh, t * 3u + 1u, vcnt);
                        uint32_t i2 = dm_read_index(mesh, t * 3u + 2u, vcnt);
                        const float *p0 = packed[i0].pos, *p1 = packed[i1].pos, *p2 = packed[i2].pos;
                        float dx1 = p1[0] - p0[0], dy1 = p1[1] - p0[1], dz1 = p1[2] - p0[2];
                        float dx2 = p2[0] - p0[0], dy2 = p2[1] - p0[1], dz2 = p2[2] - p0[2];
                        float du1 = packed[i1].uv[0] - packed[i0].uv[0];
                        float dv1 = packed[i1].uv[1] - packed[i0].uv[1];
                        float du2 = packed[i2].uv[0] - packed[i0].uv[0];
                        float dv2 = packed[i2].uv[1] - packed[i0].uv[1];
                        float det = du1 * dv2 - du2 * dv1;
                        if (fabsf(det) > 1e-8f) {
                            float inv = 1.0f / det;
                            float tx = (dx1 * dv2 - dx2 * dv1) * inv;
                            float ty = (dy1 * dv2 - dy2 * dv1) * inv;
                            float tz = (dz1 * dv2 - dz2 * dv1) * inv;
                            uint32_t ids[3];
                            ids[0] = i0; ids[1] = i1; ids[2] = i2;
                            for (int k = 0; k < 3; ++k) {
                                packed[ids[k]].tangent[0] += tx;
                                packed[ids[k]].tangent[1] += ty;
                                packed[ids[k]].tangent[2] += tz;
                            }
                        }
                    }
                }
                for (uint32_t vi = 0u; vi < vcnt; ++vi) {
                    float *tn = packed[vi].tangent;
                    const float *nm = packed[vi].normal;
                    float dot_nt = tn[0] * nm[0] + tn[1] * nm[1] + tn[2] * nm[2];
                    tn[0] -= nm[0] * dot_nt;
                    tn[1] -= nm[1] * dot_nt;
                    tn[2] -= nm[2] * dot_nt;
                    float l2 = tn[0] * tn[0] + tn[1] * tn[1] + tn[2] * tn[2];
                    if (l2 > 1e-6f) {
                        float inv = 1.0f / sqrtf(l2);
                        tn[0] *= inv; tn[1] *= inv; tn[2] *= inv;
                    } else {
                        /* Fallback basis orthogonal to vertex normal */
                        float ax = (fabsf(nm[1]) < 0.9f) ? 0.0f : 1.0f;
                        float ay = (fabsf(nm[1]) < 0.9f) ? 1.0f : 0.0f;
                        tn[0] = ay * nm[2];
                        tn[1] = -ax * nm[2];
                        tn[2] = ax * nm[1] - ay * nm[0];
                        dm_norm3(tn);
                    }
                    tn[3] = 1.0f;
                }
            }
            out_gpu->vb3d = twd_gfx_buffer_create(
                dev, TWD_GFX_BUF_VERTEX, (size_t)vcnt * sizeof(*packed), packed);
            free(packed);
        }
    }
    out_gpu->vertex_count = mesh->vertex_count;
    out_gpu->vertex_stride = mesh->vertex_stride;
    out_gpu->index_count = mesh->index_count;
    out_gpu->index_stride = mesh->index_stride;
    return 0;
}

void twd_d3dmesh_gpu_free(twd_d3dmesh_gpu_t *gpu) {
    if (!gpu) return;
    if (gpu->vb3d) twd_gfx_buffer_destroy(gpu->vb3d);
    if (gpu->vb) twd_gfx_buffer_destroy(gpu->vb);
    if (gpu->ib) twd_gfx_buffer_destroy(gpu->ib);
    memset(gpu, 0, sizeof(*gpu));
}

static void dm_project_vertex(
    const uint8_t *vp, uint32_t stride,
    float cx, float cy, float scale,
    float *out_vx, float *out_vy, float *out_vz,
    float *out_sx, float *out_sy, float *out_u, float *out_v) {
    float vx = dm_rd_f32(vp + 0u);
    float vy = dm_rd_f32(vp + 4u);
    float vz = dm_rd_f32(vp + 8u);
    float z_div = (vz + 3.0f > 0.25f) ? (vz + 3.0f) : 0.25f;
    float proj = scale / z_div;
    *out_vx = vx;
    *out_vy = vy;
    *out_vz = vz;
    *out_sx = cx + vx * proj;
    *out_sy = cy - vy * proj;
    dm_read_uv(vp, stride, out_u, out_v);
}

int twd_d3dmesh_draw_wire(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    float cx, float cy, float scale,
    const uint8_t rgba[4]) {
    if (!dev || !mesh || !mesh->vertex_data || mesh->vertex_stride < 12u ||
        !mesh->index_data || (mesh->index_stride != 2u && mesh->index_stride != 4u)) {
        return -1;
    }
    uint32_t vcnt = (uint32_t)(mesh->vertex_bytes / mesh->vertex_stride);
    uint32_t icnt = mesh->index_count;
    if (vcnt == 0u || icnt < 3u) return -1;

    uint32_t tri_cnt = icnt / 3u;
    for (uint32_t t = 0u; t < tri_cnt; ++t) {
        int32_t sx[3], sy[3];
        for (int k = 0; k < 3; ++k) {
            uint32_t idx = dm_read_index(mesh, t * 3u + (uint32_t)k, vcnt);
            const uint8_t *vp = mesh->vertex_data + (size_t)idx * (size_t)mesh->vertex_stride;
            float vx, vy, vz, fx, fy, fu, fv;
            dm_project_vertex(vp, mesh->vertex_stride, cx, cy, scale, &vx, &vy, &vz, &fx, &fy, &fu, &fv);
            sx[k] = (int32_t)(fx + 0.5f);
            sy[k] = (int32_t)(fy + 0.5f);
        }
        (void)twd_gfx_draw_line(dev, sx[0], sy[0], sx[1], sy[1], rgba);
        (void)twd_gfx_draw_line(dev, sx[1], sy[1], sx[2], sy[2], rgba);
        (void)twd_gfx_draw_line(dev, sx[2], sy[2], sx[0], sy[0], rgba);
    }
    return 0;
}

typedef struct dm_tri_sort {
    uint32_t tri_idx;
    float avg_z;
} dm_tri_sort_t;

static void dm_shade_triangle(const float vx[3], const float vy[3], const float vz[3],
                              const uint8_t base_rgba[4], twd_gfx_vertex2d_t tv[3]) {
    float ax = vx[1] - vx[0], ay = vy[1] - vy[0], az = vz[1] - vz[0];
    float bx = vx[2] - vx[0], by = vy[2] - vy[0], bz = vz[2] - vz[0];
    float nx = ay * bz - az * by;
    float ny = az * bx - ax * bz;
    float nz = ax * by - ay * bx;
    float nlen = sqrtf(nx * nx + ny * ny + nz * nz);
    float shade = 1.0f;
    if (nlen > 1e-6f) {
        float dot_l = (nx * 0.35f + ny * 0.55f - nz * 0.75f) / nlen;
        if (dot_l < 0.0f) dot_l = -dot_l;
        shade = 0.55f + 0.45f * dot_l;
    }
    for (int k = 0; k < 3; ++k) {
        tv[k].rgba[0] = (uint8_t)((float)base_rgba[0] * shade + 0.5f);
        tv[k].rgba[1] = (uint8_t)((float)base_rgba[1] * shade + 0.5f);
        tv[k].rgba[2] = (uint8_t)((float)base_rgba[2] * shade + 0.5f);
        tv[k].rgba[3] = base_rgba[3];
    }
}

int twd_d3dmesh_draw_shaded(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_gfx_texture_t *tex_or_null,
    float cx, float cy, float scale,
    const uint8_t rgba[4]) {
    if (!dev || !mesh || !mesh->vertex_data || mesh->vertex_stride < 12u ||
        !mesh->index_data || (mesh->index_stride != 2u && mesh->index_stride != 4u)) {
        return -1;
    }
    uint32_t vcnt = (uint32_t)(mesh->vertex_bytes / mesh->vertex_stride);
    uint32_t icnt = mesh->index_count;
    if (vcnt == 0u || icnt < 3u) return -1;

    static const uint8_t k_default_rgba[4] = {255u, 255u, 255u, 255u};
    const uint8_t *base_rgba = rgba ? rgba : k_default_rgba;
    uint32_t tri_cnt = icnt / 3u;

    dm_tri_sort_t order_stack[256];
    uint32_t sort_cnt = (tri_cnt <= 256u) ? tri_cnt : 0u;
    if (sort_cnt > 0u) {
        for (uint32_t t = 0u; t < sort_cnt; ++t) {
            float zsum = 0.0f;
            for (int k = 0; k < 3; ++k) {
                uint32_t idx = dm_read_index(mesh, t * 3u + (uint32_t)k, vcnt);
                zsum += dm_rd_f32(mesh->vertex_data + (size_t)idx * (size_t)mesh->vertex_stride + 8u);
            }
            order_stack[t].tri_idx = t;
            order_stack[t].avg_z = zsum * (1.0f / 3.0f);
        }
        /* Back-to-front painter's sort (largest z first) */
        for (uint32_t i = 1u; i < sort_cnt; ++i) {
            dm_tri_sort_t key = order_stack[i];
            uint32_t j = i;
            while (j > 0u && order_stack[j - 1u].avg_z < key.avg_z) {
                order_stack[j] = order_stack[j - 1u];
                j--;
            }
            order_stack[j] = key;
        }
    }

    for (uint32_t it = 0u; it < tri_cnt; ++it) {
        uint32_t t = (sort_cnt > 0u) ? order_stack[it].tri_idx : it;
        float vx[3], vy[3], vz[3];
        twd_gfx_vertex2d_t tv[3];
        for (int k = 0; k < 3; ++k) {
            uint32_t idx = dm_read_index(mesh, t * 3u + (uint32_t)k, vcnt);
            const uint8_t *vp = mesh->vertex_data + (size_t)idx * (size_t)mesh->vertex_stride;
            dm_project_vertex(vp, mesh->vertex_stride, cx, cy, scale,
                              &vx[k], &vy[k], &vz[k], &tv[k].x, &tv[k].y, &tv[k].u, &tv[k].v);
            tv[k].z = vz[k];
        }
        dm_shade_triangle(vx, vy, vz, base_rgba, tv);
        (void)twd_gfx_draw_triangle(dev, tex_or_null, tv);
    }
    return 0;
}

typedef struct dm_cam_vert {
    float wx, wy, wz;
    float wnx, wny, wnz;
    float cx, cy, cz;
    float u, v;
} dm_cam_vert_t;

static int dm_clip_near_z(const dm_cam_vert_t in_v[3], float near_z, dm_cam_vert_t out_v[4]) {
    int out_cnt = 0;
    for (int i = 0; i < 3; ++i) {
        int j = (i + 1) % 3;
        const dm_cam_vert_t *a = &in_v[i];
        const dm_cam_vert_t *b = &in_v[j];
        int in_a = (a->cz >= near_z);
        int in_b = (b->cz >= near_z);
        if (in_a && out_cnt < 4) {
            out_v[out_cnt++] = *a;
        }
        if (in_a != in_b && out_cnt < 4) {
            float denom = b->cz - a->cz;
            float t = (fabsf(denom) > 1e-6f) ? ((near_z - a->cz) / denom) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            dm_cam_vert_t m;
            m.wx = a->wx + (b->wx - a->wx) * t;
            m.wy = a->wy + (b->wy - a->wy) * t;
            m.wz = a->wz + (b->wz - a->wz) * t;
            m.wnx = a->wnx + (b->wnx - a->wnx) * t;
            m.wny = a->wny + (b->wny - a->wny) * t;
            m.wnz = a->wnz + (b->wnz - a->wnz) * t;
            m.cx = a->cx + (b->cx - a->cx) * t;
            m.cy = a->cy + (b->cy - a->cy) * t;
            m.cz = near_z;
            m.u  = a->u  + (b->u  - a->u)  * t;
            m.v  = a->v  + (b->v  - a->v)  * t;
            out_v[out_cnt++] = m;
        }
    }
    return out_cnt;
}

typedef struct dm_cam_draw_ctx {
    twd_gfx_device_t *dev;
    const twd_d3dmesh_t *mesh;
    const twd_gfx_texture_t *btex;
    const twd_gfx_scene_env_t *env;
    const float *cp;
    const float *op;
    const float *os;
    float qx, qy, qz, qw;
    int has_quat;
    float rx, ry, rz;
    float ux, uy, uz;
    float fx, fy, fz;
    float hbw, hbh, focal;
    float near_z, far_z;
    uint32_t bb_w, bb_h;
    uint32_t vcnt;
    const uint8_t *base_rgba;
    const float *skinned_xyz;
    const float *skinned_nrm;
} dm_cam_draw_ctx_t;

static void dm_quat_rotate_vec3(
    float qx, float qy, float qz, float qw, float v[3]) {
    float tx = 2.0f * (qy * v[2] - qz * v[1]);
    float ty = 2.0f * (qz * v[0] - qx * v[2]);
    float tz = 2.0f * (qx * v[1] - qy * v[0]);
    float rx_v = v[0] + qw * tx + (qy * tz - qz * ty);
    float ry_v = v[1] + qw * ty + (qz * tx - qx * tz);
    float rz_v = v[2] + qw * tz + (qx * ty - qy * tx);
    v[0] = rx_v;
    v[1] = ry_v;
    v[2] = rz_v;
}

static const twd_gfx_texture_t *dm_pick_batch_tex(
    const twd_gfx_texture_t *const *batch_textures,
    uint32_t batch_texture_count,
    uint32_t bi,
    int32_t material_index) {
    if (!batch_textures || batch_texture_count == 0u) return NULL;
    const twd_gfx_texture_t *btex = batch_textures[0];
    if (batch_texture_count > 1u) {
        uint32_t mi = (material_index >= 0) ? (uint32_t)material_index : bi;
        if (mi < batch_texture_count && batch_textures[mi]) btex = batch_textures[mi];
        else if (bi < batch_texture_count && batch_textures[bi]) btex = batch_textures[bi];
    }
    return btex;
}

static void dm_draw_cam_tri_range(const dm_cam_draw_ctx_t *ctx, uint32_t start_tri, uint32_t end_tri) {
    const twd_d3dmesh_t *mesh = ctx->mesh;
    for (uint32_t t = start_tri; t < end_tri; ++t) {
        dm_cam_vert_t raw_v[3];
        for (int k = 0; k < 3; ++k) {
            uint32_t idx = dm_read_index(mesh, t * 3u + (uint32_t)k, ctx->vcnt);
            const uint8_t *vp = mesh->vertex_data + (size_t)idx * (size_t)mesh->vertex_stride;
            float lpos[3];
            if (ctx->skinned_xyz) {
                const float *sp = ctx->skinned_xyz + (size_t)idx * 3u;
                lpos[0] = sp[0] * ctx->os[0];
                lpos[1] = sp[1] * ctx->os[1];
                lpos[2] = sp[2] * ctx->os[2];
            } else {
                lpos[0] = dm_rd_f32(vp + 0u) * ctx->os[0];
                lpos[1] = dm_rd_f32(vp + 4u) * ctx->os[1];
                lpos[2] = dm_rd_f32(vp + 8u) * ctx->os[2];
            }
            if (ctx->has_quat) {
                dm_quat_rotate_vec3(ctx->qx, ctx->qy, ctx->qz, ctx->qw, lpos);
            }
            if (ctx->skinned_nrm) {
                const float *sn = ctx->skinned_nrm + (size_t)idx * 3u;
                raw_v[k].wnx = sn[0];
                raw_v[k].wny = sn[1];
                raw_v[k].wnz = sn[2];
            } else {
                raw_v[k].wnx = 0.0f;
                raw_v[k].wny = 1.0f;
                raw_v[k].wnz = 0.0f;
            }
            float wx = lpos[0] + ctx->op[0];
            float wy = lpos[1] + ctx->op[1];
            float wz = lpos[2] + ctx->op[2];
            float dx = wx - ctx->cp[0], dy = wy - ctx->cp[1], dz = wz - ctx->cp[2];
            raw_v[k].wx = wx;
            raw_v[k].wy = wy;
            raw_v[k].wz = wz;
            raw_v[k].cx = dx * ctx->rx + dy * ctx->ry + dz * ctx->rz;
            raw_v[k].cy = dx * ctx->ux + dy * ctx->uy + dz * ctx->uz;
            raw_v[k].cz = dx * ctx->fx + dy * ctx->fy + dz * ctx->fz;
            dm_read_uv(vp, mesh->vertex_stride, &raw_v[k].u, &raw_v[k].v);
        }

        dm_cam_vert_t clipped[4];
        int ccnt = 0;
        if (raw_v[0].cz >= ctx->near_z && raw_v[1].cz >= ctx->near_z && raw_v[2].cz >= ctx->near_z) {
            if (raw_v[0].cz > ctx->far_z && raw_v[1].cz > ctx->far_z && raw_v[2].cz > ctx->far_z) {
                continue;
            }
            clipped[0] = raw_v[0];
            clipped[1] = raw_v[1];
            clipped[2] = raw_v[2];
            ccnt = 3;
        } else if (raw_v[0].cz < ctx->near_z && raw_v[1].cz < ctx->near_z && raw_v[2].cz < ctx->near_z) {
            continue;
        } else {
            ccnt = dm_clip_near_z(raw_v, ctx->near_z, clipped);
            if (ccnt < 3) continue;
        }

        for (int tri_i = 1; tri_i + 1 < ccnt; ++tri_i) {
            const dm_cam_vert_t *tri_pts[3];
            tri_pts[0] = &clipped[0];
            tri_pts[1] = &clipped[tri_i];
            tri_pts[2] = &clipped[tri_i + 1];
            float vx[3], vy[3], vz[3];
            twd_gfx_vertex2d_t tv[3];
            for (int k = 0; k < 3; ++k) {
                const dm_cam_vert_t *cv = tri_pts[k];
                vx[k] = cv->wx; vy[k] = cv->wy; vz[k] = cv->wz;
                tv[k].x = ctx->hbw + (cv->cx / cv->cz) * ctx->focal;
                tv[k].y = ctx->hbh - (cv->cy / cv->cz) * ctx->focal;
                tv[k].z = cv->cz;
                tv[k].u = cv->u;
                tv[k].v = cv->v;
            }
            if ((tv[0].x < -64.0f && tv[1].x < -64.0f && tv[2].x < -64.0f) ||
                (tv[0].x > (float)ctx->bb_w + 64.0f && tv[1].x > (float)ctx->bb_w + 64.0f && tv[2].x > (float)ctx->bb_w + 64.0f) ||
                (tv[0].y < -64.0f && tv[1].y < -64.0f && tv[2].y < -64.0f) ||
                (tv[0].y > (float)ctx->bb_h + 64.0f && tv[1].y > (float)ctx->bb_h + 64.0f && tv[2].y > (float)ctx->bb_h + 64.0f)) {
                continue;
            }
            if (ctx->skinned_nrm) {
                for (int k = 0; k < 3; ++k) {
                    float vn[3];
                    vn[0] = tri_pts[k]->wnx;
                    vn[1] = tri_pts[k]->wny;
                    vn[2] = tri_pts[k]->wnz;
                    dm_norm3(vn);
                    dm_eval_scene_color_fog(ctx->env, vn[0], vn[1], vn[2], tv[k].z, ctx->base_rgba, tv[k].rgba);
                }
            } else {
                float fn[3];
                fn[0] = (vy[1] - vy[0]) * (vz[2] - vz[0]) - (vz[1] - vz[0]) * (vy[2] - vy[0]);
                fn[1] = (vz[1] - vz[0]) * (vx[2] - vx[0]) - (vx[1] - vx[0]) * (vz[2] - vz[0]);
                fn[2] = (vx[1] - vx[0]) * (vy[2] - vy[0]) - (vy[1] - vy[0]) * (vx[2] - vx[0]);
                dm_norm3(fn);
                for (int k = 0; k < 3; ++k) {
                    dm_eval_scene_color_fog(ctx->env, fn[0], fn[1], fn[2], tv[k].z, ctx->base_rgba, tv[k].rgba);
                }
            }
            (void)twd_gfx_draw_triangle_z(ctx->dev, ctx->btex, tv);
        }
    }
}

void twd_d3dmesh_build_skin_palette(
    const twd_d3dmesh_t *mesh,
    const twd_skeleton_t *skl,
    const float *bone_world_mats,
    float *out_palette_mats) {
    if (!mesh || !out_palette_mats || mesh->bone_count == 0u) return;
    for (uint32_t bi = 0u; bi < mesh->bone_count; ++bi) {
        float *dst = out_palette_mats + (size_t)bi * 16u;
        memset(dst, 0, sizeof(float) * 16u);
        dst[0] = 1.0f; dst[5] = 1.0f; dst[10] = 1.0f; dst[15] = 1.0f;
        if (!skl || !bone_world_mats || !skl->inv_bind_mats || !mesh->bone_crcs) continue;
        int si = twd_skeleton_find_bone(skl, mesh->bone_crcs[bi]);
        if (si < 0 || (uint32_t)si >= skl->bone_count) continue;
        const float *w = bone_world_mats + (size_t)si * 16u;
        const float *ib = skl->inv_bind_mats + (size_t)si * 16u;
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                dst[r * 4 + c] =
                    w[r * 4 + 0] * ib[0 * 4 + c] +
                    w[r * 4 + 1] * ib[1 * 4 + c] +
                    w[r * 4 + 2] * ib[2 * 4 + c] +
                    w[r * 4 + 3] * ib[3 * 4 + c];
            }
        }
    }
}

static void dm_build_model_and_normal_mats(
    const float op[3], const float os[3],
    float qx, float qy, float qz, float qw, int has_quat,
    float model_col[16], float nrm_col[16]) {
    float r00 = 1.0f, r01 = 0.0f, r02 = 0.0f;
    float r10 = 0.0f, r11 = 1.0f, r12 = 0.0f;
    float r20 = 0.0f, r21 = 0.0f, r22 = 1.0f;
    if (has_quat) {
        float xx = qx * qx, yy = qy * qy, zz = qz * qz;
        float xy = qx * qy, xz = qx * qz, yz = qy * qz;
        float wx = qw * qx, wy = qw * qy, wz = qw * qz;
        r00 = 1.0f - 2.0f * (yy + zz); r01 = 2.0f * (xy - wz);        r02 = 2.0f * (xz + wy);
        r10 = 2.0f * (xy + wz);        r11 = 1.0f - 2.0f * (xx + zz); r12 = 2.0f * (yz - wx);
        r20 = 2.0f * (xz - wy);        r21 = 2.0f * (yz + wx);        r22 = 1.0f - 2.0f * (xx + yy);
    }
    memset(model_col, 0, 16u * sizeof(float));
    model_col[0]  = r00 * os[0]; model_col[1]  = r10 * os[0]; model_col[2]  = r20 * os[0];
    model_col[4]  = r01 * os[1]; model_col[5]  = r11 * os[1]; model_col[6]  = r21 * os[1];
    model_col[8]  = r02 * os[2]; model_col[9]  = r12 * os[2]; model_col[10] = r22 * os[2];
    model_col[12] = op[0];       model_col[13] = op[1];       model_col[14] = op[2];
    model_col[15] = 1.0f;

    float isx = (fabsf(os[0]) > 1e-6f) ? (1.0f / os[0]) : 1.0f;
    float isy = (fabsf(os[1]) > 1e-6f) ? (1.0f / os[1]) : 1.0f;
    float isz = (fabsf(os[2]) > 1e-6f) ? (1.0f / os[2]) : 1.0f;
    memset(nrm_col, 0, 16u * sizeof(float));
    nrm_col[0] = r00 * isx; nrm_col[1] = r10 * isx; nrm_col[2]  = r20 * isx;
    nrm_col[4] = r01 * isy; nrm_col[5] = r11 * isy; nrm_col[6]  = r21 * isy;
    nrm_col[8] = r02 * isz; nrm_col[9] = r12 * isz; nrm_col[10] = r22 * isz;
    nrm_col[15] = 1.0f;
}

static void dm_build_view_proj_mat(
    const float cp[3],
    float rx, float ry, float rz,
    float ux, float uy, float uz,
    float fx, float fy, float fz,
    float hbw, float hbh, float focal,
    float near_z, float far_z,
    float vp_col[16]) {
    float sx = (hbw > 1e-6f) ? (focal / hbw) : 1.0f;
    float sy = (hbh > 1e-6f) ? (focal / hbh) : 1.0f;
    if (near_z <= 0.005f) near_z = 0.08f;
    if (far_z <= near_z + 1.0f) far_z = 2000.0f;
    float a = (far_z + near_z) / (far_z - near_z);
    float b = (-2.0f * far_z * near_z) / (far_z - near_z);
    float dot_r = rx * cp[0] + ry * cp[1] + rz * cp[2];
    float dot_u = ux * cp[0] + uy * cp[1] + uz * cp[2];
    float dot_f = fx * cp[0] + fy * cp[1] + fz * cp[2];

    /* Column-major 4x4 matrix */
    vp_col[0]  = sx * rx; vp_col[1]  = sy * ux; vp_col[2]  = a * fx; vp_col[3]  = fx;
    vp_col[4]  = sx * ry; vp_col[5]  = sy * uy; vp_col[6]  = a * fy; vp_col[7]  = fy;
    vp_col[8]  = sx * rz; vp_col[9]  = sy * uz; vp_col[10] = a * fz; vp_col[11] = fz;
    vp_col[12] = -sx * dot_r;
    vp_col[13] = -sy * dot_u;
    vp_col[14] = b - a * dot_f;
    vp_col[15] = -dot_f;
}

static void dm_pick_batch_mat_maps(
    const twd_d3dmesh_mat_maps_t *mat_maps,
    uint32_t mat_map_count,
    const twd_gfx_texture_t *const *batch_textures,
    uint32_t batch_texture_count,
    uint32_t bi,
    int32_t material_index,
    twd_d3dmesh_mat_maps_t *out) {
    memset(out, 0, sizeof(*out));
    if (mat_maps && mat_map_count > 0u) {
        uint32_t mi = (material_index >= 0) ? (uint32_t)material_index : bi;
        if (mi < mat_map_count) *out = mat_maps[mi];
        else if (bi < mat_map_count) *out = mat_maps[bi];
        else *out = mat_maps[0];
        if (!out->diffuse) out->diffuse = mat_maps[0].diffuse;
        return;
    }
    out->diffuse = dm_pick_batch_tex(batch_textures, batch_texture_count, bi, material_index);
}

static int dm_batch_matches_pass(uint32_t render_pass, uint32_t blend_mode) {
    if (render_pass == TWD_PASS_OPAQUE) return blend_mode != TWD_BLEND_TRANSLUCENT;
    if (render_pass == TWD_PASS_TRANSLUCENT) return blend_mode == TWD_BLEND_TRANSLUCENT;
    return 1;
}

static int dm_draw_camera_gpu_internal(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_d3dmesh_gpu_t *gpu_or_null,
    const twd_d3dmesh_mat_maps_t *mat_maps,
    uint32_t mat_map_count,
    const twd_gfx_texture_t *const *batch_textures,
    uint32_t batch_texture_count,
    const float cam_pos[3],
    float cam_yaw,
    float cam_pitch,
    float fov_deg,
    const float obj_pos[3],
    const float obj_quat_or_null[4],
    const float obj_scale[3],
    const float *skin_palette_or_null,
    uint32_t skin_bone_count,
    const uint8_t rgba[4]) {
    if (!dev || !mesh || !mesh->vertex_data || mesh->vertex_stride < 12u ||
        !mesh->index_data || (mesh->index_stride != 2u && mesh->index_stride != 4u)) {
        return -1;
    }
    twd_gfx_stats_t gstats;
    memset(&gstats, 0, sizeof(gstats));
    twd_gfx_get_stats(dev, &gstats);
    uint32_t bb_w = gstats.width;
    uint32_t bb_h = gstats.height;
    if (bb_w == 0u || bb_h == 0u) return -1;
    uint32_t vcnt = (uint32_t)(mesh->vertex_bytes / mesh->vertex_stride);
    uint32_t icnt = mesh->index_count;
    if (vcnt == 0u || icnt < 3u) return -1;

    static const float k_def_cam[3] = {0.0f, 0.0f, 5.0f};
    static const float k_def_pos[3] = {0.0f, 0.0f, 0.0f};
    static const float k_def_sc[3] = {1.0f, 1.0f, 1.0f};
    static const uint8_t k_def_rgba[4] = {255u, 255u, 255u, 255u};
    const float *cp = cam_pos ? cam_pos : k_def_cam;
    const float *op = obj_pos ? obj_pos : k_def_pos;
    const float *os = obj_scale ? obj_scale : k_def_sc;
    const uint8_t *base_rgba = rgba ? rgba : k_def_rgba;

    int use_skin = (skin_palette_or_null && skin_bone_count > 0u &&
                    mesh->bone_count > 0u && mesh->blend_indices && mesh->blend_weights) ? 1 : 0;

    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    int has_quat = 0;
    if (obj_quat_or_null) {
        float ql2 = obj_quat_or_null[0] * obj_quat_or_null[0] +
                    obj_quat_or_null[1] * obj_quat_or_null[1] +
                    obj_quat_or_null[2] * obj_quat_or_null[2] +
                    obj_quat_or_null[3] * obj_quat_or_null[3];
        if (ql2 > 1e-6f) {
            float inv = 1.0f / sqrtf(ql2);
            qx = obj_quat_or_null[0] * inv;
            qy = obj_quat_or_null[1] * inv;
            qz = obj_quat_or_null[2] * inv;
            qw = obj_quat_or_null[3] * inv;
            if (fabsf(qx) > 1e-4f || fabsf(qy) > 1e-4f || fabsf(qz) > 1e-4f) {
                has_quat = 1;
            }
        }
    }

    float cy = cosf(cam_yaw), sy = sinf(cam_yaw);
    float cpitch = cosf(cam_pitch), spitch = sinf(cam_pitch);
    float rx = cy, ry = 0.0f, rz = sy;
    float fx = sy * cpitch, fy = spitch, fz = -cy * cpitch;
    float ux = -sy * spitch, uy = cpitch, uz = cy * spitch;

    float fov = (fov_deg >= 10.0f && fov_deg <= 150.0f) ? fov_deg : 55.0f;
    float half_rad = fov * 0.5f * (3.14159265f / 180.0f);
    float focal = ((float)bb_h * 0.5f) / tanf(half_rad);
    float hbw = (float)bb_w * 0.5f;
    float hbh = (float)bb_h * 0.5f;

    twd_gfx_scene_env_t scene_env;
    twd_gfx_get_scene_env(dev, &scene_env);
    float near_z = (scene_env.near_clip > 0.005f && scene_env.near_clip < 50.0f) ? scene_env.near_clip : 0.08f;
    float far_z = (scene_env.far_clip > near_z + 1.0f) ? scene_env.far_clip : 2000.0f;

    if (!scene_env.unlit && mesh->bsphere_xyzr[3] > 0.0f) {
        float bpos[3];
        bpos[0] = mesh->bsphere_xyzr[0] * os[0];
        bpos[1] = mesh->bsphere_xyzr[1] * os[1];
        bpos[2] = mesh->bsphere_xyzr[2] * os[2];
        if (has_quat) {
            dm_quat_rotate_vec3(qx, qy, qz, qw, bpos);
        }
        float bdx = (bpos[0] + op[0]) - cp[0];
        float bdy = (bpos[1] + op[1]) - cp[1];
        float bdz = (bpos[2] + op[2]) - cp[2];
        float bcz = bdx * fx + bdy * fy + bdz * fz;
        float max_s = fabsf(os[0]);
        if (fabsf(os[1]) > max_s) max_s = fabsf(os[1]);
        if (fabsf(os[2]) > max_s) max_s = fabsf(os[2]);
        float br = mesh->bsphere_xyzr[3] * max_s;
        if (use_skin) br = br * 2.0f + 2.0f;
        if (bcz + br < near_z || bcz - br > far_z) return 0;
        if (bcz > br + near_z) {
            float bcx = bdx * rx + bdy * ry + bdz * rz;
            float bcy = bdx * ux + bdy * uy + bdz * uz;
            float tan_x = hbw / focal;
            float tan_y = hbh / focal;
            float cos_inv_x = sqrtf(1.0f + tan_x * tan_x);
            float cos_inv_y = sqrtf(1.0f + tan_y * tan_y);
            if (fabsf(bcx) > (tan_x * bcz + br * cos_inv_x + 64.0f * bcz / focal) ||
                fabsf(bcy) > (tan_y * bcz + br * cos_inv_y + 64.0f * bcz / focal)) {
                return 0;
            }
        }
    }

    if (gpu_or_null && gpu_or_null->vb3d && gpu_or_null->ib &&
        twd_gfx_has_hw_mesh3d(dev) &&
        (!use_skin || skin_bone_count <= TWD_SKEL_MAX_BONES)) {
        float model_col[16], nrm_col[16], vp_col[16];
        dm_build_model_and_normal_mats(op, os, qx, qy, qz, qw, has_quat, model_col, nrm_col);
        dm_build_view_proj_mat(cp, rx, ry, rz, ux, uy, uz, fx, fy, fz, hbw, hbh, focal, near_z, far_z, vp_col);

        twd_gfx_mesh3d_batch_t stack_b[64];
        twd_gfx_mesh3d_batch_t *heap_b = NULL;
        twd_gfx_mesh3d_batch_t *blist = stack_b;
        uint32_t bcnt = 0u;
        int has_batches = (mesh->batches && mesh->batch_count > 0u) ? 1 : 0;
        if (has_batches) {
            if (mesh->batch_count > 64u) {
                heap_b = (twd_gfx_mesh3d_batch_t *)calloc(mesh->batch_count, sizeof(*heap_b));
                if (heap_b) blist = heap_b;
            }
            uint32_t max_b = heap_b ? mesh->batch_count : (mesh->batch_count < 64u ? mesh->batch_count : 64u);
            for (uint32_t bi = 0u; bi < max_b; ++bi) {
                const twd_d3dmesh_batch_t *b = &mesh->batches[bi];
                uint32_t blen = b->num_indices ? b->num_indices : (b->num_primitives * 3u);
                if (b->start_index >= icnt || blen == 0u) continue;
                if (blen > icnt - b->start_index) blen = icnt - b->start_index;
                if (blen < 3u) continue;
                twd_d3dmesh_mat_maps_t maps;
                dm_pick_batch_mat_maps(
                    mat_maps, mat_map_count, batch_textures, batch_texture_count,
                    bi, b->material_index, &maps);
                uint32_t bm = maps.diffuse ? twd_gfx_texture_get_alpha_class(maps.diffuse) : TWD_BLEND_OPAQUE;
                if (!dm_batch_matches_pass(scene_env.render_pass, bm)) continue;
                blist[bcnt].start_index = b->start_index;
                blist[bcnt].index_count = blen;
                blist[bcnt].tex_or_null = maps.diffuse;
                blist[bcnt].normal_tex_or_null = maps.normal;
                blist[bcnt].ink_tex_or_null = maps.ink;
                blist[bcnt].detail_tex_or_null = maps.detail;
                blist[bcnt].blend_mode = bm;
                bcnt++;
            }
        } else {
            twd_d3dmesh_mat_maps_t maps;
            dm_pick_batch_mat_maps(
                mat_maps, mat_map_count, batch_textures, batch_texture_count, 0u, 0, &maps);
            uint32_t bm = maps.diffuse ? twd_gfx_texture_get_alpha_class(maps.diffuse) : TWD_BLEND_OPAQUE;
            if (dm_batch_matches_pass(scene_env.render_pass, bm)) {
                blist[0].start_index = 0u;
                blist[0].index_count = icnt;
                blist[0].tex_or_null = maps.diffuse;
                blist[0].normal_tex_or_null = maps.normal;
                blist[0].ink_tex_or_null = maps.ink;
                blist[0].detail_tex_or_null = maps.detail;
                blist[0].blend_mode = bm;
                bcnt = 1u;
            }
        }
        if (bcnt == 0u) {
            free(heap_b);
            return 0;
        }
        int hw_rc = twd_gfx_draw_mesh3d_batches(
            dev, gpu_or_null->vb3d, gpu_or_null->ib, mesh->index_stride,
            blist, bcnt, model_col, nrm_col, vp_col,
            use_skin ? skin_palette_or_null : NULL,
            use_skin ? skin_bone_count : 0u, base_rgba);
        free(heap_b);
        if (hw_rc == 0) return 0;
    }

    if (!twd_gfx_backbuffer_data(dev, NULL, NULL, NULL)) return -1;

    float *skinned_xyz = NULL;
    float *skinned_nrm = NULL;
    if (use_skin) {
        skinned_xyz = (float *)malloc((size_t)vcnt * 3u * sizeof(float));
    }
    if (mesh->normals) {
        skinned_nrm = (float *)malloc((size_t)vcnt * 3u * sizeof(float));
    }
    float isx = (fabsf(os[0]) > 1e-6f) ? (1.0f / os[0]) : 1.0f;
    float isy = (fabsf(os[1]) > 1e-6f) ? (1.0f / os[1]) : 1.0f;
    float isz = (fabsf(os[2]) > 1e-6f) ? (1.0f / os[2]) : 1.0f;

    if (skinned_xyz || skinned_nrm) {
        for (uint32_t vi = 0u; vi < vcnt; ++vi) {
            const uint8_t *vp = mesh->vertex_data + (size_t)vi * (size_t)mesh->vertex_stride;
            float bx = dm_rd_f32(vp + 0u);
            float by = dm_rd_f32(vp + 4u);
            float bz = dm_rd_f32(vp + 8u);
            float nvec[3] = {0.0f, 1.0f, 0.0f};
            if (skinned_nrm) {
                nvec[0] = (float)mesh->normals[(size_t)vi * 4u + 0u] / 127.0f;
                nvec[1] = (float)mesh->normals[(size_t)vi * 4u + 1u] / 127.0f;
                nvec[2] = (float)mesh->normals[(size_t)vi * 4u + 2u] / 127.0f;
                dm_norm3(nvec);
            }
            if (use_skin && skinned_xyz) {
                const uint8_t *bi = &mesh->blend_indices[(size_t)vi * 4u];
                float w[4];
                dm_unpack_blend_weights(mesh->blend_weights[vi], w);

                float acc_x = 0.0f, acc_y = 0.0f, acc_z = 0.0f, wsum = 0.0f;
                float n_x = 0.0f, n_y = 0.0f, n_z = 0.0f;
                for (int k = 0; k < 4; ++k) {
                    if (w[k] <= 1e-6f) continue;
                    uint32_t bone_i = bi[k];
                    if (bone_i < skin_bone_count) {
                        const float *m = skin_palette_or_null + (size_t)bone_i * 16u;
                        acc_x += w[k] * (m[0] * bx + m[1] * by + m[2] * bz + m[3]);
                        acc_y += w[k] * (m[4] * bx + m[5] * by + m[6] * bz + m[7]);
                        acc_z += w[k] * (m[8] * bx + m[9] * by + m[10] * bz + m[11]);
                        if (skinned_nrm) {
                            n_x += w[k] * (m[0] * nvec[0] + m[1] * nvec[1] + m[2] * nvec[2]);
                            n_y += w[k] * (m[4] * nvec[0] + m[5] * nvec[1] + m[6] * nvec[2]);
                            n_z += w[k] * (m[8] * nvec[0] + m[9] * nvec[1] + m[10] * nvec[2]);
                        }
                    } else {
                        acc_x += w[k] * bx;
                        acc_y += w[k] * by;
                        acc_z += w[k] * bz;
                        if (skinned_nrm) {
                            n_x += w[k] * nvec[0];
                            n_y += w[k] * nvec[1];
                            n_z += w[k] * nvec[2];
                        }
                    }
                    wsum += w[k];
                }
                if (wsum > 1e-5f) {
                    if (fabsf(wsum - 1.0f) > 1e-4f) {
                        float inv_w = 1.0f / wsum;
                        acc_x *= inv_w; acc_y *= inv_w; acc_z *= inv_w;
                    }
                    skinned_xyz[(size_t)vi * 3u + 0u] = acc_x;
                    skinned_xyz[(size_t)vi * 3u + 1u] = acc_y;
                    skinned_xyz[(size_t)vi * 3u + 2u] = acc_z;
                    if (skinned_nrm) {
                        nvec[0] = n_x; nvec[1] = n_y; nvec[2] = n_z;
                    }
                } else {
                    skinned_xyz[(size_t)vi * 3u + 0u] = bx;
                    skinned_xyz[(size_t)vi * 3u + 1u] = by;
                    skinned_xyz[(size_t)vi * 3u + 2u] = bz;
                }
            }
            if (skinned_nrm) {
                nvec[0] *= isx;
                nvec[1] *= isy;
                nvec[2] *= isz;
                if (has_quat) {
                    dm_quat_rotate_vec3(qx, qy, qz, qw, nvec);
                }
                dm_norm3(nvec);
                skinned_nrm[(size_t)vi * 3u + 0u] = nvec[0];
                skinned_nrm[(size_t)vi * 3u + 1u] = nvec[1];
                skinned_nrm[(size_t)vi * 3u + 2u] = nvec[2];
            }
        }
    }

    dm_cam_draw_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.dev = dev;
    ctx.mesh = mesh;
    ctx.env = &scene_env;
    ctx.cp = cp;
    ctx.op = op;
    ctx.os = os;
    ctx.qx = qx; ctx.qy = qy; ctx.qz = qz; ctx.qw = qw;
    ctx.has_quat = has_quat;
    ctx.rx = rx; ctx.ry = ry; ctx.rz = rz;
    ctx.ux = ux; ctx.uy = uy; ctx.uz = uz;
    ctx.fx = fx; ctx.fy = fy; ctx.fz = fz;
    ctx.hbw = hbw; ctx.hbh = hbh; ctx.focal = focal;
    ctx.near_z = near_z; ctx.far_z = far_z;
    ctx.bb_w = bb_w; ctx.bb_h = bb_h;
    ctx.vcnt = vcnt;
    ctx.base_rgba = base_rgba;
    ctx.skinned_xyz = skinned_xyz;
    ctx.skinned_nrm = skinned_nrm;

    uint32_t tri_cnt = icnt / 3u;
    if (mesh->batches && mesh->batch_count > 0u) {
        for (uint32_t bi = 0u; bi < mesh->batch_count; ++bi) {
            const twd_d3dmesh_batch_t *b = &mesh->batches[bi];
            uint32_t blen = b->num_indices ? b->num_indices : (b->num_primitives * 3u);
            uint32_t st_tri = b->start_index / 3u;
            uint32_t en_tri = (b->start_index + blen) / 3u;
            if (st_tri >= tri_cnt) continue;
            if (en_tri > tri_cnt) en_tri = tri_cnt;
            if (en_tri <= st_tri) continue;
            twd_d3dmesh_mat_maps_t maps;
            dm_pick_batch_mat_maps(
                mat_maps, mat_map_count, batch_textures, batch_texture_count,
                bi, b->material_index, &maps);
            uint32_t bm = maps.diffuse ? twd_gfx_texture_get_alpha_class(maps.diffuse) : TWD_BLEND_OPAQUE;
            if (!dm_batch_matches_pass(scene_env.render_pass, bm)) continue;
            ctx.btex = maps.diffuse;
            dm_draw_cam_tri_range(&ctx, st_tri, en_tri);
        }
        free(skinned_nrm);
        free(skinned_xyz);
        return 0;
    }
    {
        twd_d3dmesh_mat_maps_t maps;
        dm_pick_batch_mat_maps(
            mat_maps, mat_map_count, batch_textures, batch_texture_count, 0u, 0, &maps);
        uint32_t bm = maps.diffuse ? twd_gfx_texture_get_alpha_class(maps.diffuse) : TWD_BLEND_OPAQUE;
        if (dm_batch_matches_pass(scene_env.render_pass, bm)) {
            ctx.btex = maps.diffuse;
            dm_draw_cam_tri_range(&ctx, 0u, tri_cnt);
        }
    }
    free(skinned_nrm);
    free(skinned_xyz);
    return 0;
}

int twd_d3dmesh_draw_camera_gpu(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_d3dmesh_gpu_t *gpu_or_null,
    const twd_gfx_texture_t *const *batch_textures,
    uint32_t batch_texture_count,
    const float cam_pos[3],
    float cam_yaw,
    float cam_pitch,
    float fov_deg,
    const float obj_pos[3],
    const float obj_quat_or_null[4],
    const float obj_scale[3],
    const float *skin_palette_or_null,
    uint32_t skin_bone_count,
    const uint8_t rgba[4]) {
    return dm_draw_camera_gpu_internal(
        dev, mesh, gpu_or_null, NULL, 0u, batch_textures, batch_texture_count,
        cam_pos, cam_yaw, cam_pitch, fov_deg, obj_pos, obj_quat_or_null, obj_scale,
        skin_palette_or_null, skin_bone_count, rgba);
}

int twd_d3dmesh_draw_camera_gpu_mat(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_d3dmesh_gpu_t *gpu_or_null,
    const twd_d3dmesh_mat_maps_t *mat_maps,
    uint32_t mat_map_count,
    const float cam_pos[3],
    float cam_yaw,
    float cam_pitch,
    float fov_deg,
    const float obj_pos[3],
    const float obj_quat_or_null[4],
    const float obj_scale[3],
    const float *skin_palette_or_null,
    uint32_t skin_bone_count,
    const uint8_t rgba[4]) {
    return dm_draw_camera_gpu_internal(
        dev, mesh, gpu_or_null, mat_maps, mat_map_count, NULL, 0u,
        cam_pos, cam_yaw, cam_pitch, fov_deg, obj_pos, obj_quat_or_null, obj_scale,
        skin_palette_or_null, skin_bone_count, rgba);
}

int twd_d3dmesh_draw_camera_skinned(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_gfx_texture_t *const *batch_textures,
    uint32_t batch_texture_count,
    const float cam_pos[3],
    float cam_yaw,
    float cam_pitch,
    float fov_deg,
    const float obj_pos[3],
    const float obj_quat_or_null[4],
    const float obj_scale[3],
    const float *skin_palette_or_null,
    uint32_t skin_bone_count,
    const uint8_t rgba[4]) {
    return twd_d3dmesh_draw_camera_gpu(
        dev, mesh, NULL, batch_textures, batch_texture_count,
        cam_pos, cam_yaw, cam_pitch, fov_deg,
        obj_pos, obj_quat_or_null, obj_scale,
        skin_palette_or_null, skin_bone_count, rgba);
}

int twd_d3dmesh_draw_camera_xform(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_gfx_texture_t *const *batch_textures,
    uint32_t batch_texture_count,
    const float cam_pos[3],
    float cam_yaw,
    float cam_pitch,
    float fov_deg,
    const float obj_pos[3],
    const float obj_quat_or_null[4],
    const float obj_scale[3],
    const uint8_t rgba[4]) {
    return twd_d3dmesh_draw_camera_skinned(
        dev, mesh, batch_textures, batch_texture_count,
        cam_pos, cam_yaw, cam_pitch, fov_deg,
        obj_pos, obj_quat_or_null, obj_scale,
        NULL, 0u, rgba);
}

int twd_d3dmesh_draw_camera_multi(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_gfx_texture_t *const *batch_textures,
    uint32_t batch_texture_count,
    const float cam_pos[3],
    float cam_yaw,
    float cam_pitch,
    float fov_deg,
    const float obj_pos[3],
    const float obj_scale[3],
    const uint8_t rgba[4]) {
    return twd_d3dmesh_draw_camera_xform(
        dev, mesh, batch_textures, batch_texture_count,
        cam_pos, cam_yaw, cam_pitch, fov_deg,
        obj_pos, NULL, obj_scale, rgba);
}

int twd_d3dmesh_draw_camera(
    twd_gfx_device_t *dev,
    const twd_d3dmesh_t *mesh,
    const twd_gfx_texture_t *tex_or_null,
    const float cam_pos[3],
    float cam_yaw,
    float cam_pitch,
    float fov_deg,
    const float obj_pos[3],
    const float obj_scale[3],
    const uint8_t rgba[4]) {
    const twd_gfx_texture_t *arr[1];
    arr[0] = tex_or_null;
    return twd_d3dmesh_draw_camera_multi(
        dev, mesh, tex_or_null ? arr : NULL, tex_or_null ? 1u : 0u,
        cam_pos, cam_yaw, cam_pitch, fov_deg, obj_pos, obj_scale, rgba);
}
