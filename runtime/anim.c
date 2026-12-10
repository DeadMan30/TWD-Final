#include "twd_runtime.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint32_t anim_rd_u32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static int32_t anim_rd_i32(const uint8_t *p) {
    int32_t v;
    memcpy(&v, p, 4);
    return v;
}

static uint64_t anim_rd_u64(const uint8_t *p) {
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
}

static float anim_rd_f32(const uint8_t *p) {
    float v;
    memcpy(&v, p, 4);
    return v;
}

static void anim_quat_norm(float q[4]) {
    float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (n2 > 1e-12f) {
        float inv = 1.0f / sqrtf(n2);
        q[0] *= inv;
        q[1] *= inv;
        q[2] *= inv;
        q[3] *= inv;
    } else {
        q[0] = 0.0f;
        q[1] = 0.0f;
        q[2] = 0.0f;
        q[3] = 1.0f;
    }
}

static void anim_quat_mul(const float a[4], const float b[4], float out[4]) {
    float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    float y = a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2];
    float z = a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0];
    float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    out[0] = x;
    out[1] = y;
    out[2] = z;
    out[3] = w;
}

static void anim_quat_nlerp(const float a[4], const float b[4], float u, float out[4]) {
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float s = (dot < 0.0f) ? -1.0f : 1.0f;
    float oma = 1.0f - u;
    out[0] = oma * a[0] + (u * s) * b[0];
    out[1] = oma * a[1] + (u * s) * b[1];
    out[2] = oma * a[2] + (u * s) * b[2];
    out[3] = oma * a[3] + (u * s) * b[3];
    anim_quat_norm(out);
}

static void anim_mat4_from_tq(const float pos[3], const float quat[4], float m[16]) {
    float q[4];
    q[0] = quat[0]; q[1] = quat[1]; q[2] = quat[2]; q[3] = quat[3];
    anim_quat_norm(q);
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float xx = x * x, yy = y * y, zz = z * z;
    float xy = x * y, xz = x * z, yz = y * z;
    float wx = w * x, wy = w * y, wz = w * z;

    m[0]  = 1.0f - 2.0f * (yy + zz);
    m[1]  = 2.0f * (xy - wz);
    m[2]  = 2.0f * (xz + wy);
    m[3]  = pos[0];

    m[4]  = 2.0f * (xy + wz);
    m[5]  = 1.0f - 2.0f * (xx + zz);
    m[6]  = 2.0f * (yz - wx);
    m[7]  = pos[1];

    m[8]  = 2.0f * (xz - wy);
    m[9]  = 2.0f * (yz + wx);
    m[10] = 1.0f - 2.0f * (xx + yy);
    m[11] = pos[2];

    m[12] = 0.0f;
    m[13] = 0.0f;
    m[14] = 0.0f;
    m[15] = 1.0f;
}

static void anim_mat4_mul(const float a[16], const float b[16], float out[16]) {
    float tmp[16];
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            tmp[r * 4 + c] =
                a[r * 4 + 0] * b[0 * 4 + c] +
                a[r * 4 + 1] * b[1 * 4 + c] +
                a[r * 4 + 2] * b[2 * 4 + c] +
                a[r * 4 + 3] * b[3 * 4 + c];
        }
    }
    memcpy(out, tmp, sizeof(tmp));
}

static void anim_mat4_rigid_inv(const float m[16], float out[16]) {
    /* Fast exact inverse for rigid 4x4 (or fallback to cofactor if needed) */
    float sx = m[0] * m[0] + m[4] * m[4] + m[8] * m[8];
    float sy = m[1] * m[1] + m[5] * m[5] + m[9] * m[9];
    float sz = m[2] * m[2] + m[6] * m[6] + m[10] * m[10];
    if (sx < 1e-8f) sx = 1.0f;
    if (sy < 1e-8f) sy = 1.0f;
    if (sz < 1e-8f) sz = 1.0f;
    float isx = 1.0f / sx, isy = 1.0f / sy, isz = 1.0f / sz;

    out[0] = m[0] * isx; out[1] = m[4] * isx; out[2]  = m[8] * isx;
    out[4] = m[1] * isy; out[5] = m[5] * isy; out[6]  = m[9] * isy;
    out[8] = m[2] * isz; out[9] = m[6] * isz; out[10] = m[10] * isz;

    float tx = m[3], ty = m[7], tz = m[11];
    out[3]  = -(out[0] * tx + out[1] * ty + out[2]  * tz);
    out[7]  = -(out[4] * tx + out[5] * ty + out[6]  * tz);
    out[11] = -(out[8] * tx + out[9] * ty + out[10] * tz);

    out[12] = 0.0f;
    out[13] = 0.0f;
    out[14] = 0.0f;
    out[15] = 1.0f;
}

int twd_skeleton_parse_memory(const void *data, size_t size, twd_skeleton_t *out) {
    if (!data || !out || size < 16u) return -1;
    memset(out, 0, sizeof(*out));

    twd_metastream_header_t hdr;
    if (twd_metastream_parse_header(data, size, &hdr) != 0) return -1;
    if (hdr.default_size < 8u || hdr.payload_offset + hdr.default_size > size) return -1;

    const uint8_t *def = (const uint8_t *)data + hdr.payload_offset;
    size_t def_sz = hdr.default_size;

    uint32_t count = anim_rd_u32(def + 4u);
    if (count == 0u || count > 2048u) return -1;

    out->bones = (twd_skeleton_bone_t *)calloc(count, sizeof(twd_skeleton_bone_t));
    out->inv_bind_mats = (float *)calloc((size_t)count * 16u, sizeof(float));
    if (!out->bones || !out->inv_bind_mats) {
        twd_skeleton_free(out);
        return -1;
    }
    out->bone_count = count;

    size_t sp = 8u;
    for (uint32_t i = 0u; i < count; i++) {
        if (sp + 64u > def_sz) {
            twd_skeleton_free(out);
            return -1;
        }
        twd_skeleton_bone_t *b = &out->bones[i];
        b->joint_crc = anim_rd_u64(def + sp);
        b->parent_crc = anim_rd_u64(def + sp + 8u);
        b->parent_index = anim_rd_i32(def + sp + 16u);
        b->mirror_crc = anim_rd_u64(def + sp + 20u);
        b->mirror_index = anim_rd_i32(def + sp + 28u);
        for (int k = 0; k < 3; k++) b->local_pos[k] = anim_rd_f32(def + sp + 32u + (size_t)k * 4u);
        for (int k = 0; k < 4; k++) b->local_quat[k] = anim_rd_f32(def + sp + 44u + (size_t)k * 4u);
        anim_quat_norm(b->local_quat);

        uint32_t rx_blk = anim_rd_u32(def + sp + 60u);
        if (rx_blk < 4u || sp + 60u + (size_t)rx_blk + 36u > def_sz) {
            twd_skeleton_free(out);
            return -1;
        }
        if (rx_blk >= 32u) {
            for (int k = 0; k < 4; k++) b->rest_rot[k] = anim_rd_f32(def + sp + 64u + (size_t)k * 4u);
            for (int k = 0; k < 3; k++) b->rest_pos[k] = anim_rd_f32(def + sp + 80u + (size_t)k * 4u);
            anim_quat_norm(b->rest_rot);
        } else {
            b->rest_rot[3] = 1.0f;
        }

        size_t o = sp + 60u + (size_t)rx_blk;
        for (int k = 0; k < 3; k++) {
            b->global_trans_scale[k] = anim_rd_f32(def + o + (size_t)k * 4u);
            b->local_trans_scale[k]  = anim_rd_f32(def + o + 12u + (size_t)k * 4u);
            b->anim_trans_scale[k]   = anim_rd_f32(def + o + 24u + (size_t)k * 4u);
        }
        o += 36u;

        if (o + 4u > def_sz) { twd_skeleton_free(out); return -1; }
        uint32_t rg_blk = anim_rd_u32(def + o);
        if (rg_blk < 4u || o + (size_t)rg_blk + 4u > def_sz) { twd_skeleton_free(out); return -1; }
        o += (size_t)rg_blk;

        uint32_t cn_blk = anim_rd_u32(def + o);
        if (cn_blk < 4u || o + (size_t)cn_blk + 4u > def_sz) { twd_skeleton_free(out); return -1; }
        o += (size_t)cn_blk;

        b->flags = anim_rd_u32(def + o);
        sp = o + 4u;
    }

    /* Fix missing parent indices via CRC lookup if parent_index < 0 && parent_crc != 0 */
    for (uint32_t i = 0u; i < count; i++) {
        if (out->bones[i].parent_index < 0 && out->bones[i].parent_crc != 0u) {
            int p = twd_skeleton_find_bone(out, out->bones[i].parent_crc);
            if (p >= 0 && (uint32_t)p != i) out->bones[i].parent_index = (int32_t)p;
        }
    }

    float *bind_world = (float *)malloc((size_t)count * 16u * sizeof(float));
    if (!bind_world) {
        twd_skeleton_free(out);
        return -1;
    }
    twd_skeleton_eval_fk(out, NULL, bind_world);
    for (uint32_t i = 0u; i < count; i++) {
        anim_mat4_rigid_inv(&bind_world[(size_t)i * 16u], &out->inv_bind_mats[(size_t)i * 16u]);
    }
    free(bind_world);
    return 0;
}

void twd_skeleton_free(twd_skeleton_t *skl) {
    if (!skl) return;
    free(skl->bones);
    free(skl->inv_bind_mats);
    memset(skl, 0, sizeof(*skl));
}

int twd_skeleton_find_bone(const twd_skeleton_t *skl, uint64_t joint_crc) {
    if (!skl || !skl->bones || joint_crc == 0u) return -1;
    for (uint32_t i = 0u; i < skl->bone_count; i++) {
        if (skl->bones[i].joint_crc == joint_crc) return (int)i;
    }
    return -1;
}

static void anim_eval_bone_recursive(
    const twd_skeleton_t *skl,
    const twd_pose_bone_t *local_poses,
    uint32_t idx,
    uint8_t *state,
    float *out_world) {
    if (state[idx] == 2u) return;
    if (state[idx] == 1u) {
        /* Cycle guard fallback */
        float lp[3], lq[4];
        if (local_poses) {
            memcpy(lp, local_poses[idx].pos, 12u);
            memcpy(lq, local_poses[idx].quat, 16u);
        } else {
            memcpy(lp, skl->bones[idx].local_pos, 12u);
            memcpy(lq, skl->bones[idx].local_quat, 16u);
        }
        anim_mat4_from_tq(lp, lq, &out_world[(size_t)idx * 16u]);
        state[idx] = 2u;
        return;
    }
    state[idx] = 1u;

    float local_m[16];
    if (local_poses) {
        anim_mat4_from_tq(local_poses[idx].pos, local_poses[idx].quat, local_m);
    } else {
        float ml[16], mr[16];
        anim_mat4_from_tq(skl->bones[idx].local_pos, skl->bones[idx].local_quat, ml);
        anim_mat4_from_tq(skl->bones[idx].rest_pos, skl->bones[idx].rest_rot, mr);
        anim_mat4_mul(ml, mr, local_m);
    }

    int32_t pi = skl->bones[idx].parent_index;
    if (pi >= 0 && (uint32_t)pi < skl->bone_count) {
        anim_eval_bone_recursive(skl, local_poses, (uint32_t)pi, state, out_world);
        anim_mat4_mul(&out_world[(size_t)pi * 16u], local_m, &out_world[(size_t)idx * 16u]);
    } else {
        memcpy(&out_world[(size_t)idx * 16u], local_m, sizeof(local_m));
    }
    state[idx] = 2u;
}

void twd_skeleton_eval_fk(
    const twd_skeleton_t *skl,
    const twd_pose_bone_t *local_poses_or_null,
    float *out_world_mats) {
    if (!skl || !skl->bones || !out_world_mats || skl->bone_count == 0u) return;
    uint8_t stack_state[512];
    uint8_t *state = (skl->bone_count <= 512u)
        ? stack_state
        : (uint8_t *)calloc(skl->bone_count, 1u);
    if (!state) return;
    if (skl->bone_count <= 512u) memset(state, 0, skl->bone_count);

    for (uint32_t i = 0u; i < skl->bone_count; i++) {
        if (state[i] == 0u) {
            anim_eval_bone_recursive(skl, local_poses_or_null, i, state, out_world_mats);
        }
    }
    if (state != stack_state) free(state);
}

void twd_skeleton_init_rest_pose(
    const twd_skeleton_t *skl,
    twd_pose_bone_t *out_local_poses) {
    if (!skl || !skl->bones || !out_local_poses) return;
    for (uint32_t i = 0u; i < skl->bone_count; i++) {
        memcpy(out_local_poses[i].pos, skl->bones[i].local_pos, 12u);
        memcpy(out_local_poses[i].quat, skl->bones[i].local_quat, 16u);
        out_local_poses[i].has_pos = 1u;
        out_local_poses[i].has_rot = 1u;
    }
}

static int anim_parse_cspk2_block(const uint8_t *pay, size_t pay_sz, twd_anm_cspk2_t *out) {
    if (pay_sz < 0x60u) return -1;
    for (int i = 0; i < 3; i++) {
        out->dpos_min[i]   = anim_rd_f32(pay + 0x00u + (size_t)i * 4u);
        out->dpos_scale[i] = anim_rd_f32(pay + 0x0cu + (size_t)i * 4u)
            * (i == 0 ? (1.0f / 1023.0f) : (1.0f / 2047.0f));
        out->drot_min[i]   = anim_rd_f32(pay + 0x18u + (size_t)i * 4u);
        out->drot_scale[i] = anim_rd_f32(pay + 0x24u + (size_t)i * 4u)
            * (i == 0 ? (1.0f / 1023.0f) : (1.0f / 2047.0f));
        out->fpos_min[i]   = anim_rd_f32(pay + 0x30u + (size_t)i * 4u);
        out->fpos_scale[i] = anim_rd_f32(pay + 0x3cu + (size_t)i * 4u)
            * (i == 0 ? (1.0f / 1048575.0f) : (1.0f / 4194303.0f));
    }
    out->time_scale = anim_rd_f32(pay + 0x48u);
    uint32_t bc = anim_rd_u32(pay + 0x4cu);
    uint32_t sb = anim_rd_u32(pay + 0x50u);
    if (bc == 0u || bc > 4096u) return -1;

    size_t crcs_off = 0x60u + (size_t)sb;
    size_t cmds_off = crcs_off + (size_t)bc * 8u;
    if (cmds_off > pay_sz) return -1;
    size_t cmd_bytes = pay_sz - cmds_off;
    uint32_t cmd_cnt = (uint32_t)(cmd_bytes / 4u);

    out->bone_count = bc;
    out->sample_bytes = sb;
    out->cmd_count = cmd_cnt;
    if (sb > 0u) {
        out->samples = (uint8_t *)malloc(sb);
        if (!out->samples) return -1;
        memcpy(out->samples, pay + 0x60u, sb);
    }
    out->bone_crcs = (uint64_t *)malloc((size_t)bc * sizeof(uint64_t));
    if (!out->bone_crcs) return -1;
    for (uint32_t i = 0u; i < bc; i++) {
        out->bone_crcs[i] = anim_rd_u64(pay + crcs_off + (size_t)i * 8u);
    }
    if (cmd_cnt > 0u) {
        out->cmds = (uint32_t *)malloc((size_t)cmd_cnt * sizeof(uint32_t));
        if (!out->cmds) return -1;
        for (uint32_t i = 0u; i < cmd_cnt; i++) {
            out->cmds[i] = anim_rd_u32(pay + cmds_off + (size_t)i * 4u);
        }
    }
    return 0;
}

int twd_anm_parse_memory(const void *data, size_t size, twd_anm_t *out) {
    if (!data || !out || size < 16u) return -1;
    memset(out, 0, sizeof(*out));

    twd_metastream_header_t hdr;
    if (twd_metastream_parse_header(data, size, &hdr) != 0) return -1;
    if (hdr.default_size < 0x21u || hdr.payload_offset + hdr.default_size > size) return -1;

    const uint8_t *def = (const uint8_t *)data + hdr.payload_offset;
    size_t def_sz = hdr.default_size;

    out->version = anim_rd_u32(def + 0x00u);
    if (out->version != 5u) return -1;
    out->flags = anim_rd_u32(def + 0x04u);
    out->name_crc = anim_rd_u64(def + 0x08u);
    out->length_sec = anim_rd_f32(def + 0x10u);
    out->additive_mask = anim_rd_u32(def + 0x14u);
    out->is_additive = (out->additive_mask != 0u) ? 1 : 0;

    uint32_t val_cnt = anim_rd_u32(def + 0x1du);
    if (val_cnt > 128u) val_cnt = 128u;
    size_t off = 0x21u;

    for (uint32_t vi = 0u; vi < val_cnt && off + 8u <= def_sz; vi++) {
        uint32_t tag = anim_rd_u32(def + off + 4u);
        if (tag >= 1u && tag <= 8u) {
            size_t hdr_sz = 8u + (size_t)tag * 12u + 4u;
            if (off + hdr_sz > def_sz) break;
            uint32_t sub_blk = anim_rd_u32(def + off + 8u + (size_t)tag * 12u);
            if ((size_t)sub_blk > def_sz - (off + hdr_sz)) break;
            const uint8_t *pay = def + off + hdr_sz;
            int has_norm = (tag == 1u) ? 1 : 0;
            int has_add = 0;
            for (uint32_t ti = 0u; ti < tag; ++ti) {
                uint64_t tcrc = anim_rd_u64(def + off + 8u + (size_t)ti * 12u);
                if (tcrc == 0x5d3e9fc6fa9369bfULL) has_norm = 1;
                if (tcrc == 0x6b070125830ef084ULL) has_add = 1;
            }
            if (!out->has_cspk2 && (has_norm || has_add)) {
                if (anim_parse_cspk2_block(pay, sub_blk, &out->cspk2) == 0) {
                    out->has_cspk2 = 1;
                    if (has_add) out->is_additive = 1;
                }
            }
            off += hdr_sz + (size_t)sub_blk;
        } else {
            break;
        }
    }
    return 0;
}

void twd_anm_free(twd_anm_t *anm) {
    if (!anm) return;
    free(anm->cspk2.bone_crcs);
    free(anm->cspk2.samples);
    free(anm->cspk2.cmds);
    free(anm->root_keys);
    memset(anm, 0, sizeof(*anm));
}

typedef struct anim_chan_state {
    float prev_t;
    float next_t;
    float prev[4];
    float next[4];
    uint8_t valid;
} anim_chan_state_t;

void twd_anm_eval_skeleton_pose(
    const twd_anm_t *anm,
    const twd_skeleton_t *skl,
    float time_sec,
    float weight,
    int loop,
    twd_pose_bone_t *io_local_poses) {
    if (!anm || !skl || !io_local_poses || weight <= 0.0f) return;
    if (!anm->has_cspk2 || anm->cspk2.bone_count == 0u || anm->cspk2.cmd_count == 0u) return;

    const twd_anm_cspk2_t *c = &anm->cspk2;
    float eval_t = time_sec;
    if (anm->length_sec > 1e-6f) {
        if (loop) {
            eval_t = fmodf(eval_t, anm->length_sec);
            if (eval_t < 0.0f) eval_t += anm->length_sec;
        } else {
            if (eval_t < 0.0f) eval_t = 0.0f;
            if (eval_t > anm->length_sec) eval_t = anm->length_sec;
        }
    } else {
        eval_t = 0.0f;
    }

    uint32_t nb = c->bone_count;
    anim_chan_state_t *pos_ch = (anim_chan_state_t *)calloc(nb, sizeof(anim_chan_state_t));
    anim_chan_state_t *rot_ch = (anim_chan_state_t *)calloc(nb, sizeof(anim_chan_state_t));
    if (!pos_ch || !rot_ch) {
        free(pos_ch);
        free(rot_ch);
        return;
    }
    for (uint32_t b = 0u; b < nb; b++) {
        pos_ch[b].prev_t = -1.0f;
        pos_ch[b].next_t = -1.0f;
        rot_ch[b].prev_t = -1.0f;
        rot_ch[b].next_t = -1.0f;
        rot_ch[b].prev[3] = 1.0f;
        rot_ch[b].next[3] = 1.0f;
    }

    const float t0 = (float)(c->cmds[0] & 0xffffu) * (1.0f / 65535.0f) * c->time_scale;
    const float eff_t = (eval_t > t0) ? eval_t : t0;

    float fq_cache[4][4];
    float dq_cache[4][4];
    float fp_cache[4][3];
    float dp_cache[4][3];
    uint32_t fq_idx = 4u, dq_idx = 4u, fp_idx = 4u, dp_idx = 4u;
    size_t sp_cur = 0u;

    const float inv_sqrt2 = -0.707106769f;
    const float k20 = 1.41421356f / 1048575.0f;
    const float k22 = 1.41421356f / 4194303.0f;

    for (uint32_t ci = 0u; ci < c->cmd_count; ci++) {
        uint32_t cmd = c->cmds[ci];
        uint16_t fb = (uint16_t)(cmd >> 16);
        uint32_t b = (uint32_t)(fb & 0xfffu);
        if (b >= nb) break;
        float key_t = (float)(cmd & 0xffffu) * (1.0f / 65535.0f) * c->time_scale;

        if (fb & 0x4000u) {
            if (rot_ch[b].next_t > eff_t) break;
            rot_ch[b].prev_t = rot_ch[b].next_t;
            memcpy(rot_ch[b].prev, rot_ch[b].next, 16u);
            rot_ch[b].next_t = key_t;
            rot_ch[b].valid = 1u;

            if (fb & 0x8000u) {
                if (dq_idx >= 4u) {
                    if (sp_cur + 16u > c->sample_bytes) break;
                    dq_idx = 0u;
                    for (int k = 0; k < 4; k++) {
                        uint32_t w = anim_rd_u32(c->samples + sp_cur + (size_t)k * 4u);
                        float dx = c->drot_min[0] + (float)(w & 0x3ffu) * c->drot_scale[0];
                        float dy = c->drot_min[1] + (float)((w >> 10) & 0x7ffu) * c->drot_scale[1];
                        float dz = c->drot_min[2] + (float)((w >> 21) & 0x7ffu) * c->drot_scale[2];
                        float s = 1.0f - dx * dx - dy * dy - dz * dz;
                        dq_cache[k][0] = dx;
                        dq_cache[k][1] = dy;
                        dq_cache[k][2] = dz;
                        dq_cache[k][3] = (s > 0.0f) ? sqrtf(s) : 0.0f;
                    }
                    sp_cur += 16u;
                }
                const float *dq = dq_cache[dq_idx++];
                const float *pq = rot_ch[b].prev;
                rot_ch[b].next[0] = dq[3] * pq[0] + dq[0] * pq[3] + dq[2] * pq[1] - dq[1] * pq[2];
                rot_ch[b].next[1] = dq[3] * pq[1] + dq[1] * pq[3] + dq[0] * pq[2] - dq[2] * pq[0];
                rot_ch[b].next[2] = dq[3] * pq[2] + dq[2] * pq[3] + dq[1] * pq[0] - dq[0] * pq[1];
                rot_ch[b].next[3] = dq[3] * pq[3] - dq[0] * pq[0] - dq[1] * pq[1] - dq[2] * pq[2];
                anim_quat_norm(rot_ch[b].next);
            } else {
                if (fq_idx >= 4u) {
                    if (sp_cur + 32u > c->sample_bytes) break;
                    fq_idx = 0u;
                    for (int k = 0; k < 4; k++) {
                        uint32_t w0 = anim_rd_u32(c->samples + sp_cur + (size_t)k * 4u);
                        uint32_t w1 = anim_rd_u32(c->samples + sp_cur + 16u + (size_t)k * 4u);
                        uint32_t ix = (w0 & 0x3ffu) | ((w1 & 0x3ffu) << 10);
                        uint32_t iy = ((w0 >> 10) & 0x7ffu) | (((w1 >> 10) & 0x7ffu) << 11);
                        uint32_t iz = ((w0 >> 21) & 0x7ffu) | (((w1 >> 21) & 0x7ffu) << 11);
                        float qx = inv_sqrt2 + (float)ix * k20;
                        float qy = inv_sqrt2 + (float)iy * k22;
                        float qz = inv_sqrt2 + (float)iz * k22;
                        float s = 1.0f - qx * qx - qy * qy - qz * qz;
                        fq_cache[k][0] = qx;
                        fq_cache[k][1] = qy;
                        fq_cache[k][2] = qz;
                        fq_cache[k][3] = (s > 0.0f) ? sqrtf(s) : 0.0f;
                    }
                    sp_cur += 32u;
                }
                const float *fq = fq_cache[fq_idx++];
                uint32_t drop = ((uint32_t)fb >> 12) & 3u;
                rot_ch[b].next[0] = fq[drop ^ 0u];
                rot_ch[b].next[1] = fq[drop ^ 1u];
                rot_ch[b].next[2] = fq[drop ^ 2u];
                rot_ch[b].next[3] = fq[drop ^ 3u];
            }
            if (rot_ch[b].prev_t == -1.0f) {
                memcpy(rot_ch[b].prev, rot_ch[b].next, 16u);
            }
        } else {
            if (pos_ch[b].next_t > eff_t) break;
            pos_ch[b].prev_t = pos_ch[b].next_t;
            memcpy(pos_ch[b].prev, pos_ch[b].next, 12u);
            pos_ch[b].next_t = key_t;
            pos_ch[b].valid = 1u;

            if (fb & 0x8000u) {
                if (dp_idx >= 4u) {
                    if (sp_cur + 16u > c->sample_bytes) break;
                    dp_idx = 0u;
                    for (int k = 0; k < 4; k++) {
                        uint32_t w = anim_rd_u32(c->samples + sp_cur + (size_t)k * 4u);
                        dp_cache[k][0] = c->dpos_min[0] + (float)(w & 0x3ffu) * c->dpos_scale[0];
                        dp_cache[k][1] = c->dpos_min[1] + (float)((w >> 10) & 0x7ffu) * c->dpos_scale[1];
                        dp_cache[k][2] = c->dpos_min[2] + (float)((w >> 21) & 0x7ffu) * c->dpos_scale[2];
                    }
                    sp_cur += 16u;
                }
                const float *dp = dp_cache[dp_idx++];
                pos_ch[b].next[0] = pos_ch[b].prev[0] + dp[0];
                pos_ch[b].next[1] = pos_ch[b].prev[1] + dp[1];
                pos_ch[b].next[2] = pos_ch[b].prev[2] + dp[2];
            } else {
                if (fp_idx >= 4u) {
                    if (sp_cur + 32u > c->sample_bytes) break;
                    fp_idx = 0u;
                    for (int k = 0; k < 4; k++) {
                        uint32_t w0 = anim_rd_u32(c->samples + sp_cur + (size_t)k * 4u);
                        uint32_t w1 = anim_rd_u32(c->samples + sp_cur + 16u + (size_t)k * 4u);
                        uint32_t ix = (w0 & 0x3ffu) | ((w1 & 0x3ffu) << 10);
                        uint32_t iy = ((w0 >> 10) & 0x7ffu) | (((w1 >> 10) & 0x7ffu) << 11);
                        uint32_t iz = ((w0 >> 21) & 0x7ffu) | (((w1 >> 21) & 0x7ffu) << 11);
                        fp_cache[k][0] = c->fpos_min[0] + (float)ix * c->fpos_scale[0];
                        fp_cache[k][1] = c->fpos_min[1] + (float)iy * c->fpos_scale[1];
                        fp_cache[k][2] = c->fpos_min[2] + (float)iz * c->fpos_scale[2];
                    }
                    sp_cur += 32u;
                }
                memcpy(pos_ch[b].next, fp_cache[fp_idx++], 12u);
            }
            if (pos_ch[b].prev_t == -1.0f) {
                memcpy(pos_ch[b].prev, pos_ch[b].next, 12u);
            }
        }
    }

    float w = (weight > 1.0f) ? 1.0f : weight;
    for (uint32_t b = 0u; b < nb; b++) {
        if (!pos_ch[b].valid && !rot_ch[b].valid) continue;
        int si = twd_skeleton_find_bone(skl, c->bone_crcs[b]);
        if (si < 0) continue;

        if (pos_ch[b].valid) {
            float dtp = pos_ch[b].next_t - pos_ch[b].prev_t;
            float u = (dtp > 1e-6f) ? ((eff_t - pos_ch[b].prev_t) / dtp) : 1.0f;
            if (u < 0.0f) u = 0.0f;
            if (u > 1.0f) u = 1.0f;

            float p_anim[3];
            for (int k = 0; k < 3; k++) {
                p_anim[k] = pos_ch[b].prev[k] + u * (pos_ch[b].next[k] - pos_ch[b].prev[k]);
            }
            const float *slp = skl->bones[si].local_pos;
            float slen = sqrtf(slp[0] * slp[0] + slp[1] * slp[1] + slp[2] * slp[2]);
            if (slen > 1e-5f) {
                p_anim[0] *= slen;
                p_anim[1] *= slen;
                p_anim[2] *= slen;
            }
            if (anm->is_additive) {
                io_local_poses[si].pos[0] += p_anim[0] * w;
                io_local_poses[si].pos[1] += p_anim[1] * w;
                io_local_poses[si].pos[2] += p_anim[2] * w;
            } else if (w >= 0.9999f) {
                memcpy(io_local_poses[si].pos, p_anim, 12u);
            } else {
                for (int k = 0; k < 3; k++) {
                    io_local_poses[si].pos[k] += w * (p_anim[k] - io_local_poses[si].pos[k]);
                }
            }
            io_local_poses[si].has_pos = 1u;
        }

        if (rot_ch[b].valid) {
            float dtr = rot_ch[b].next_t - rot_ch[b].prev_t;
            float u = (dtr > 1e-6f) ? ((eff_t - rot_ch[b].prev_t) / dtr) : 1.0f;
            if (u < 0.0f) u = 0.0f;
            if (u > 1.0f) u = 1.0f;

            float q_anim[4];
            anim_quat_nlerp(rot_ch[b].prev, rot_ch[b].next, u, q_anim);
            if (anm->is_additive) {
                float id[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                float q_w[4], q_res[4];
                anim_quat_nlerp(id, q_anim, w, q_w);
                anim_quat_mul(io_local_poses[si].quat, q_w, q_res);
                anim_quat_norm(q_res);
                memcpy(io_local_poses[si].quat, q_res, 16u);
            } else if (w >= 0.9999f) {
                memcpy(io_local_poses[si].quat, q_anim, 16u);
            } else {
                float q_res[4];
                anim_quat_nlerp(io_local_poses[si].quat, q_anim, w, q_res);
                memcpy(io_local_poses[si].quat, q_res, 16u);
            }
            io_local_poses[si].has_rot = 1u;
        }
    }

    free(pos_ch);
    free(rot_ch);
}
