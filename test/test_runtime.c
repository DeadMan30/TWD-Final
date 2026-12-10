/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_runtime.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TWD_CHECK(cond)                                                     \
    do {                                                                    \
        if (!(cond)) {                                                      \
            fprintf(stderr, "test_runtime failed at %s:%d: %s\n",           \
                    __FILE__, __LINE__, #cond);                             \
            return 1;                                                       \
        }                                                                   \
    } while (0)

static int dummy_fn(void) {
    return 42;
}

typedef struct thread_test_ctx {
    twd_sem_t *sem;
    int value;
} thread_test_ctx_t;

typedef struct loop_test_ctx {
    int inited;
    int ticks;
    int renders;
    int shutdown;
} loop_test_ctx_t;

static int test_loop_init(void *user) {
    ((loop_test_ctx_t *)user)->inited = 1;
    return 0;
}

static void test_loop_tick(void *user, uint64_t dt_ns) {
    (void)dt_ns;
    ((loop_test_ctx_t *)user)->ticks++;
}

static void test_loop_render(void *user, twd_gfx_device_t *gfx) {
    (void)gfx;
    ((loop_test_ctx_t *)user)->renders++;
}

static void test_loop_shutdown(void *user) {
    ((loop_test_ctx_t *)user)->shutdown = 1;
}

static int g_attach_hook_ran = 0;
static void test_attach_hook_cb(void) {
    g_attach_hook_ran = 1;
}

static int worker_thread_fn(void *arg) {
    thread_test_ctx_t *ctx = (thread_test_ctx_t *)arg;
    twd_sem_post(ctx->sem, 1);
    return ctx->value + 8;
}

static void ttarch_wr_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void ttarch_wr_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void ttarch_wr_u64(uint8_t *p, uint64_t v) {
    ttarch_wr_u32(p, (uint32_t)(v & 0xFFFFFFFFULL));
    ttarch_wr_u32(p + 4u, (uint32_t)((v >> 32) & 0xFFFFFFFFULL));
}

static int synthetic_xor_decrypt(uint32_t chunk_index, void *buf, size_t len, void *user) {
    uint8_t key = (uint8_t)((uintptr_t)user ^ (uintptr_t)chunk_index);
    uint8_t *p = (uint8_t *)buf;
    for (size_t i = 0u; i < len; ++i) p[i] ^= key;
    return 0;
}

typedef struct mock_gl_state {
    uint32_t next_id;
    int32_t active_buffers;
    int32_t active_textures;
    int32_t active_programs;
    int32_t active_vaos;
    uint32_t shader_compiles;
    uint32_t program_links;
    uint32_t buffer_uploads;
    size_t last_vbo_bytes;
    twd_gfx_vertex2d_t last_verts[64];
    size_t last_vert_count;
    uint32_t tex_uploads;
    uint32_t clear_calls;
    uint32_t last_clear_mask;
    uint32_t draw_arrays_calls;
    uint32_t draw_arrays_verts_total;
    uint32_t saw_depth_enabled_draws;
    uint32_t saw_depth_disabled_draws;
    uint32_t saw_tex_enabled_draws;
    uint32_t saw_tex_disabled_draws;
    int depth_enabled;
    float u_use_z;
    float u_use_tex;
    float vp_w, vp_h;
    uint32_t swap_calls;
    uint32_t draw_elements_calls;
    uint32_t draw_elements_indices_total;
    uint32_t uniform_mat4_calls;
    uint32_t active_tex_unit_mask;
    float last_use_norm;
    float last_use_ink;
    float last_use_detail;
    int32_t last_alpha_mode;
    uint32_t saw_depth_mask_off;
} mock_gl_state_t;

static mock_gl_state_t s_mgl;

static void mgl_viewport(int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)x; (void)y; s_mgl.vp_w = (float)w; s_mgl.vp_h = (float)h;
}
static void mgl_clear_color(float r, float g, float b, float a) {
    (void)r; (void)g; (void)b; (void)a;
}
static void mgl_clear(uint32_t mask) {
    s_mgl.clear_calls++; s_mgl.last_clear_mask = mask;
}
static void mgl_gen_buffers(int32_t n, uint32_t *out) {
    for (int32_t i = 0; i < n; ++i) { out[i] = s_mgl.next_id++; s_mgl.active_buffers++; }
}
static void mgl_del_buffers(int32_t n, const uint32_t *ids) {
    for (int32_t i = 0; i < n; ++i) { if (ids[i]) s_mgl.active_buffers--; }
}
static void mgl_bind_buffer(uint32_t tgt, uint32_t buf) { (void)tgt; (void)buf; }
static void mgl_buffer_data(uint32_t tgt, ptrdiff_t sz, const void *data, uint32_t usage) {
    (void)tgt; (void)usage;
    s_mgl.buffer_uploads++;
    s_mgl.last_vbo_bytes = (size_t)sz;
    if (data && sz > 0) {
        size_t vc = (size_t)sz / sizeof(twd_gfx_vertex2d_t);
        if (vc > 64u) vc = 64u;
        memcpy(s_mgl.last_verts, data, vc * sizeof(twd_gfx_vertex2d_t));
        s_mgl.last_vert_count = vc;
    }
}
static void mgl_buffer_sub_data(uint32_t tgt, ptrdiff_t off, ptrdiff_t sz, const void *d) {
    (void)tgt; (void)off; (void)sz; (void)d;
}
static void mgl_gen_textures(int32_t n, uint32_t *out) {
    for (int32_t i = 0; i < n; ++i) { out[i] = s_mgl.next_id++; s_mgl.active_textures++; }
}
static void mgl_del_textures(int32_t n, const uint32_t *ids) {
    for (int32_t i = 0; i < n; ++i) { if (ids[i]) s_mgl.active_textures--; }
}
static void mgl_active_texture(uint32_t tex) {
    if (tex >= 0x84C0u && tex < 0x84C8u) {
        s_mgl.active_tex_unit_mask |= (1u << (tex - 0x84C0u));
    }
}
static void mgl_bind_texture(uint32_t tgt, uint32_t tex) { (void)tgt; (void)tex; }
static void mgl_tex_image_2d(uint32_t t, int32_t l, int32_t ifmt, int32_t w, int32_t h,
                             int32_t b, uint32_t fmt, uint32_t ty, const void *px) {
    (void)t; (void)l; (void)ifmt; (void)w; (void)h; (void)b; (void)fmt; (void)ty; (void)px;
    s_mgl.tex_uploads++;
}
static void mgl_tex_sub_image_2d(uint32_t t, int32_t l, int32_t x, int32_t y, int32_t w, int32_t h,
                                 uint32_t fmt, uint32_t ty, const void *px) {
    (void)t; (void)l; (void)x; (void)y; (void)w; (void)h; (void)fmt; (void)ty; (void)px;
    s_mgl.tex_uploads++;
}
static void mgl_tex_param(uint32_t t, uint32_t p, int32_t v) { (void)t; (void)p; (void)v; }
static uint32_t mgl_create_shader(uint32_t ty) { (void)ty; return s_mgl.next_id++; }
static void mgl_shader_src(uint32_t s, int32_t c, const char *const *str, const int32_t *l) {
    (void)s; (void)c; (void)str; (void)l;
}
static void mgl_compile_shader(uint32_t s) { (void)s; s_mgl.shader_compiles++; }
static void mgl_delete_shader(uint32_t s) { (void)s; }
static void mgl_get_shader_iv(uint32_t s, uint32_t p, int32_t *out) {
    (void)s; (void)p; if (out) *out = 1;
}
static uint32_t mgl_create_program(void) { s_mgl.active_programs++; return s_mgl.next_id++; }
static void mgl_attach_shader(uint32_t p, uint32_t s) { (void)p; (void)s; }
static void mgl_link_program(uint32_t p) { (void)p; s_mgl.program_links++; }
static void mgl_use_program(uint32_t p) { (void)p; }
static void mgl_delete_program(uint32_t p) { if (p) s_mgl.active_programs--; }
static void mgl_get_program_iv(uint32_t p, uint32_t pn, int32_t *out) {
    (void)p; (void)pn; if (out) *out = 1;
}
static int32_t mgl_get_attrib(uint32_t p, const char *name) {
    (void)p;
    if (strcmp(name, "a_pos") == 0) return 0;
    if (strcmp(name, "a_uv") == 0) return 1;
    if (strcmp(name, "a_col") == 0) return 2;
    if (strcmp(name, "a_nrm") == 0) return 3;
    if (strcmp(name, "a_bone_idx") == 0) return 4;
    if (strcmp(name, "a_bone_w") == 0) return 5;
    if (strcmp(name, "a_tan") == 0) return 6;
    return -1;
}
static int32_t mgl_get_unif(uint32_t p, const char *name) {
    (void)p;
    if (strcmp(name, "u_viewport") == 0) return 10;
    if (strcmp(name, "u_tex") == 0) return 11;
    if (strcmp(name, "u_use_tex") == 0) return 12;
    if (strcmp(name, "u_use_z") == 0) return 13;
    if (strcmp(name, "u_model") == 0) return 14;
    if (strcmp(name, "u_nrm_mat") == 0) return 15;
    if (strcmp(name, "u_vp") == 0) return 16;
    if (strcmp(name, "u_color") == 0) return 17;
    if (strcmp(name, "u_use_skin") == 0) return 18;
    if (strcmp(name, "u_bone_count") == 0) return 19;
    if (strcmp(name, "u_bone_tex") == 0) return 20;
    if (strcmp(name, "u_norm_tex") == 0) return 21;
    if (strcmp(name, "u_ink_tex") == 0) return 22;
    if (strcmp(name, "u_detail_tex") == 0) return 23;
    if (strcmp(name, "u_use_norm") == 0) return 24;
    if (strcmp(name, "u_use_ink") == 0) return 25;
    if (strcmp(name, "u_use_detail") == 0) return 26;
    if (strcmp(name, "u_alpha_mode") == 0) return 27;
    if (strcmp(name, "u_cam_pos") == 0) return 28;
    return -1;
}
static void mgl_enable_vaa(uint32_t idx) { (void)idx; }
static void mgl_disable_vaa(uint32_t idx) { (void)idx; }
static void mgl_vap(uint32_t idx, int32_t sz, uint32_t ty, uint8_t norm, int32_t st, const void *ptr) {
    (void)idx; (void)sz; (void)ty; (void)norm; (void)st; (void)ptr;
}
static void mgl_u1i(int32_t loc, int32_t v) {
    (void)loc; (void)v;
}
static void mgl_u1f(int32_t loc, float v) {
    if (loc == 12) s_mgl.u_use_tex = v;
    else if (loc == 13) s_mgl.u_use_z = v;
    else if (loc == 24) s_mgl.last_use_norm = v;
    else if (loc == 25) s_mgl.last_use_ink = v;
    else if (loc == 26) s_mgl.last_use_detail = v;
    else if (loc == 27) s_mgl.last_alpha_mode = (int32_t)(v + 0.5f);
}
static void mgl_u2f(int32_t loc, float x, float y) { (void)loc; (void)x; (void)y; }
static void mgl_u3f(int32_t loc, float x, float y, float z) { (void)loc; (void)x; (void)y; (void)z; }
static void mgl_u4f(int32_t loc, float x, float y, float z, float w) {
    (void)loc; (void)x; (void)y; (void)z; (void)w;
}
static void mgl_u4fv(int32_t loc, int32_t cnt, const float *v) { (void)loc; (void)cnt; (void)v; }
static void mgl_um4fv(int32_t loc, int32_t cnt, uint8_t tr, const float *v) {
    (void)loc; (void)tr; (void)v;
    if (cnt > 0) s_mgl.uniform_mat4_calls += (uint32_t)cnt;
}
static void mgl_get_iv(uint32_t pname, int32_t *out) {
    (void)pname; if (out) *out = 1024;
}
static void mgl_cull(uint32_t mode) { (void)mode; }
static void mgl_enable(uint32_t cap) { if (cap == 0x0B71u) s_mgl.depth_enabled = 1; }
static void mgl_disable(uint32_t cap) { if (cap == 0x0B71u) s_mgl.depth_enabled = 0; }
static void mgl_depth_func(uint32_t fn) { (void)fn; }
static void mgl_depth_mask(uint8_t m) {
    if (m == 0u) s_mgl.saw_depth_mask_off++;
}
static void mgl_blend_func(uint32_t s, uint32_t d) { (void)s; (void)d; }
static void mgl_gen_vaos(int32_t n, uint32_t *out) {
    for (int32_t i = 0; i < n; ++i) { out[i] = s_mgl.next_id++; s_mgl.active_vaos++; }
}
static void mgl_del_vaos(int32_t n, const uint32_t *ids) {
    for (int32_t i = 0; i < n; ++i) { if (ids[i]) s_mgl.active_vaos--; }
}
static void mgl_bind_vao(uint32_t vao) { (void)vao; }
static void mgl_draw_arrays(uint32_t mode, int32_t first, int32_t count) {
    (void)mode; (void)first;
    s_mgl.draw_arrays_calls++;
    s_mgl.draw_arrays_verts_total += (uint32_t)count;
    if (s_mgl.depth_enabled && s_mgl.u_use_z > 0.5f) s_mgl.saw_depth_enabled_draws++;
    if (!s_mgl.depth_enabled && s_mgl.u_use_z < 0.5f) s_mgl.saw_depth_disabled_draws++;
    if (s_mgl.u_use_tex > 0.5f) s_mgl.saw_tex_enabled_draws++;
    else s_mgl.saw_tex_disabled_draws++;
}
static void mgl_draw_elements(uint32_t mode, int32_t count, uint32_t type, const void *idx) {
    (void)mode; (void)type; (void)idx;
    s_mgl.draw_elements_calls++;
    if (count > 0) s_mgl.draw_elements_indices_total += (uint32_t)count;
}
static int mgl_swap(void *user) {
    (void)user;
    s_mgl.swap_calls++;
    return 1;
}

int main(void) {
    TWD_CHECK(twd_platform_init() == 0);
    uint64_t t0 = twd_time_now_ns();
    uint64_t t1 = twd_time_now_ns();
    TWD_CHECK(t1 >= t0);

    twd_register_hook(0x14036f0d0ULL, "engine_qpc_scale", (void *)&dummy_fn);
    TWD_CHECK(twd_hook_count() == 1);
    const twd_hook_entry_t *e = twd_find_hook(0x14036f0d0ULL);
    TWD_CHECK(e != NULL);
    TWD_CHECK(e->replacement == (void *)&dummy_fn);
    TWD_CHECK(twd_find_hook(0x140000000ULL) == NULL);

    TWD_CHECK(twd_qpc_freq() > 0);
    uint64_t q0 = twd_qpc_now();
    uint32_t ms0 = twd_ticks_ms();
    twd_sleep_ms(1);
    twd_thread_yield();
    uint64_t q1 = twd_qpc_now();
    TWD_CHECK(q1 >= q0);
    (void)ms0;

    TWD_CHECK(twd_pid() != 0);
    TWD_CHECK(twd_tid() != 0);

    twd_mutex_t mtx;
    TWD_CHECK(twd_mutex_init(&mtx) == 0);
    twd_mutex_lock(&mtx);
    twd_mutex_lock(&mtx); /* verify recursive acquisition */
    twd_mutex_unlock(&mtx);
    twd_mutex_unlock(&mtx);
    twd_mutex_destroy(&mtx);

    uint32_t tls_key = twd_tls_alloc();
    TWD_CHECK(tls_key != TWD_TLS_INVALID);
    TWD_CHECK(twd_tls_get(tls_key) == NULL);
    int sentinel = 12345;
    TWD_CHECK(twd_tls_set(tls_key, &sentinel) == 0);
    TWD_CHECK(twd_tls_get(tls_key) == &sentinel);
    TWD_CHECK(twd_tls_free(tls_key) == 0);

    twd_debug_output("twd runtime selftest\n");

    twd_set_last_error(0x1234u);
    TWD_CHECK(twd_last_error() == 0x1234u);

    uint8_t *vm = (uint8_t *)twd_vm_alloc(4096, 0);
    TWD_CHECK(vm != NULL);
    vm[0] = 0x42u;
    vm[4095] = 0x99u;
    TWD_CHECK(twd_vm_protect(vm, 4096, 0, 0) == 0);
    TWD_CHECK(vm[0] == 0x42u);
    twd_vm_free(vm, 4096);

    char *hp = (char *)twd_heap_alloc(16);
    TWD_CHECK(hp != NULL);
    memcpy(hp, "twd", 4);
    hp = (char *)twd_heap_realloc(hp, 64);
    TWD_CHECK(hp != NULL && strcmp(hp, "twd") == 0);
    twd_heap_free(hp);

    twd_event_t ev;
    TWD_CHECK(twd_event_init(&ev, 0, 0) == 0);
    TWD_CHECK(twd_event_wait(&ev, 0) == TWD_WAIT_TIMEOUT);
    TWD_CHECK(twd_event_set(&ev) == 0);
    TWD_CHECK(twd_event_wait(&ev, 100) == TWD_WAIT_OK);
    TWD_CHECK(twd_event_wait(&ev, 0) == TWD_WAIT_TIMEOUT); /* auto-reset check */
    TWD_CHECK(twd_event_set(&ev) == 0);
    TWD_CHECK(twd_event_reset(&ev) == 0);
    TWD_CHECK(twd_event_wait(&ev, 0) == TWD_WAIT_TIMEOUT);
    twd_event_destroy(&ev);

    const char *tmp_file = "twd_pal_test.tmp";
    twd_file_t tf;
    TWD_CHECK(twd_file_open(tmp_file, TWD_FILE_OPEN_READ | TWD_FILE_OPEN_WRITE | TWD_FILE_CREATE, &tf) == 0);
    TWD_CHECK(twd_file_write(&tf, "TWD4", 4) == 4);
    TWD_CHECK(twd_file_flush(&tf) == 0);
    TWD_CHECK(twd_file_seek(&tf, 0, TWD_SEEK_SET) == 0);
    char rbuf[5] = {0};
    TWD_CHECK(twd_file_read(&tf, rbuf, 4) == 4);
    TWD_CHECK(memcmp(rbuf, "TWD4", 4) == 0);
    TWD_CHECK(twd_file_close(&tf) == 0);
    TWD_CHECK(twd_file_delete(tmp_file) == 0);

    uint16_t u16[16];
    char u8[32];
    int n16 = twd_utf8_to_utf16("TWD\xE2\x9C\x93", -1, u16, 16);
    TWD_CHECK(n16 == 5 && u16[3] == 0x2713u && u16[4] == 0u);
    int n8 = twd_utf16_to_utf8(u16, -1, u8, 32);
    TWD_CHECK(n8 == 7 && strcmp(u8, "TWD\xE2\x9C\x93") == 0);

    char exe_buf[512];
    TWD_CHECK(twd_exe_path(exe_buf, sizeof(exe_buf)) > 0);

    twd_sem_t sem;
    TWD_CHECK(twd_sem_init(&sem, 0, 4) == 0);
    TWD_CHECK(twd_sem_wait(&sem, 0) == TWD_WAIT_TIMEOUT);

    thread_test_ctx_t tctx;
    tctx.sem = &sem;
    tctx.value = 34;
    twd_thread_t th;
    TWD_CHECK(twd_thread_create(&th, worker_thread_fn, &tctx) == 0);
    TWD_CHECK(twd_sem_wait(&sem, 5000) == TWD_WAIT_OK);
    int th_rc = 0;
    TWD_CHECK(twd_thread_join(&th, &th_rc) == 0);
    TWD_CHECK(th_rc == 42);
    twd_sem_destroy(&sem);

    void *self_mod = twd_dynlib_open(NULL);
    TWD_CHECK(self_mod != NULL);
    twd_dynlib_close(self_mod);

    TWD_CHECK(twd_alert_box("TWD-Final", "alert test", 0u) == TWD_ALERT_OK);
    TWD_CHECK(twd_alert_box("TWD-Final", "yesno test", 4u) == TWD_ALERT_YES);

    twd_window_t *win = twd_window_create("TWD4 Test Window", 10, 20, 1280, 720, 0u);
    TWD_CHECK(win != NULL && twd_window_is_valid(win) == 1);
    twd_window_show(win, 1);
    TWD_CHECK(win->visible == 1);
    twd_window_set_rect(win, 0, 0, 1920, 1080);
    int cw = 0, ch = 0;
    twd_window_get_client_rect(win, &cw, &ch);
    TWD_CHECK(cw == 1920 && ch == 1080);
    char wtitle[64];
    TWD_CHECK(twd_window_get_title(win, wtitle, sizeof(wtitle)) > 0);
    TWD_CHECK(strcmp(wtitle, "TWD4 Test Window") == 0);

    twd_win_event_t ev_in;
    ev_in.kind = TWD_EVT_KEY;
    ev_in.window_id = (uintptr_t)win;
    ev_in.param1 = 0x41u;
    ev_in.param2 = 1;
    twd_window_push_event(&ev_in);
    twd_win_event_t ev_out;
    TWD_CHECK(twd_window_poll_event(&ev_out) == 1);
    TWD_CHECK(ev_out.kind == TWD_EVT_KEY && ev_out.param1 == 0x41u);
    twd_post_quit(7);
    TWD_CHECK(twd_window_poll_event(&ev_out) == 1 && ev_out.kind == TWD_EVT_QUIT);
    int qcode = 0;
    TWD_CHECK(twd_quit_requested(&qcode) == 1 && qcode == 7);
    twd_window_destroy(win);
    TWD_CHECK(twd_window_is_valid(win) == 0);

    TWD_CHECK(twd_system_metric(TWD_METRIC_SCREEN_W) > 0);
    TWD_CHECK(twd_system_metric(TWD_METRIC_SCREEN_H) > 0);
    TWD_CHECK(twd_cpu_count() >= 1u);
    TWD_CHECK(twd_page_size() >= 4096u);
    TWD_CHECK(twd_unix_time_ns() > 1000000000000000000ULL);
    TWD_CHECK(twd_timer_begin_period(1u) == 0);
    TWD_CHECK(twd_timer_end_period(1u) == 0);

    uint8_t ic_buf[16];
    memset(ic_buf, 0x90, sizeof(ic_buf));
    twd_icache_flush(ic_buf, sizeof(ic_buf));

    char cwd_buf[512];
    TWD_CHECK(twd_getcwd(cwd_buf, sizeof(cwd_buf)) > 0);
    TWD_CHECK(twd_setenv("TWD_PAL_ENV_TEST", "ok42") == 0);
    char env_buf[32];
    TWD_CHECK(twd_getenv("TWD_PAL_ENV_TEST", env_buf, sizeof(env_buf)) == 4);
    TWD_CHECK(strcmp(env_buf, "ok42") == 0);

    const uint16_t u16_a[] = {'A', 'b', 'c', 0};
    const uint16_t u16_b[] = {'a', 'B', 'C', 0};
    TWD_CHECK(twd_utf16_len(u16_a) == 3u);
    TWD_CHECK(twd_utf16_cmp(u16_a, u16_b, 0) != 0);
    TWD_CHECK(twd_utf16_cmp(u16_a, u16_b, 1) == 0);

    TWD_CHECK(twd_mkdir("twd_pal_dir_tmp") == 0);
    TWD_CHECK(twd_path_is_dir("twd_pal_dir_tmp") == 1);
    twd_file_t df;
    TWD_CHECK(twd_file_open("twd_pal_dir_tmp/a.bin", TWD_FILE_OPEN_READ | TWD_FILE_OPEN_WRITE | TWD_FILE_CREATE, &df) == 0);
    TWD_CHECK(twd_file_write(&df, "ABCDEFGH", 8) == 8);
    TWD_CHECK(twd_file_truncate(&df, 4) == 0);
    TWD_CHECK(twd_file_close(&df) == 0);
    TWD_CHECK(twd_file_rename("twd_pal_dir_tmp/a.bin", "twd_pal_dir_tmp/b.bin") == 0);
    TWD_CHECK(twd_file_exists("twd_pal_dir_tmp/b.bin") == 1);
    twd_dir_t dir;
    TWD_CHECK(twd_dir_open("twd_pal_dir_tmp", &dir) == 0);
    twd_dir_entry_t dent;
    int saw_b = 0;
    while (twd_dir_next(&dir, &dent) > 0) {
        if (strcmp(dent.name, "b.bin") == 0) saw_b = 1;
    }
    twd_dir_close(&dir);
    TWD_CHECK(saw_b == 1);
    TWD_CHECK(twd_file_delete("twd_pal_dir_tmp/b.bin") == 0);
    TWD_CHECK(twd_rmdir("twd_pal_dir_tmp") == 0);

    twd_alert("TWD-Final", "runtime alert check");

    /* Graphics PAL + D3D11 -> Vulkan/GLES COM shim */
    TWD_CHECK(twd_gfx_select_backend(TWD_GFX_BACKEND_VULKAN) == TWD_GFX_BACKEND_VULKAN);
    twd_window_t *gwin = twd_window_create("TWD4 Gfx", 0, 0, 1280, 720, 0u);
    TWD_CHECK(gwin != NULL);
    uint32_t feat = 0u;
    void *d3d_dev = NULL;
    void *d3d_ctx = NULL;
    void *dxgi_sw = NULL;
    TWD_CHECK(twd_d3d11_create_device_shim(gwin, 0u, 0u, &feat, &d3d_dev, &d3d_ctx, &dxgi_sw) == 0);
    TWD_CHECK(feat == TWD_D3D11_FEATURE_LEVEL_11_0);
    TWD_CHECK(d3d_dev != NULL && d3d_ctx != NULL && dxgi_sw != NULL);

    void *const *dev_vtbl = *(void *const **)d3d_dev;
    void *const *ctx_vtbl = *(void *const **)d3d_ctx;
    void *const *sw_vtbl  = *(void *const **)dxgi_sw;

    typedef uint32_t (*fn_get_fl_t)(void *);
    typedef void (*fn_get_ctx_t)(void *, void **);
    typedef int32_t (*fn_create_buf_t)(void *, const twd_d3d11_buffer_desc_t *,
                                       const twd_d3d11_subresource_data_t *, void **);
    typedef int32_t (*fn_create_tex_t)(void *, const twd_d3d11_tex2d_desc_t *,
                                       const twd_d3d11_subresource_data_t *, void **);
    typedef int32_t (*fn_create_rtv_t)(void *, const void *, const void *, void **);
    typedef void (*fn_clear_rtv_t)(void *, void *, const float[4]);
    typedef void (*fn_set_vp_t)(void *, uint32_t, const twd_d3d11_viewport_t *);
    typedef void (*fn_draw_t)(void *, uint32_t, uint32_t);
    typedef int32_t (*fn_present_t)(void *, uint32_t, uint32_t);
    typedef int32_t (*fn_resize_t)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    typedef uint32_t (*fn_release_t)(void *);

    TWD_CHECK(((fn_get_fl_t)dev_vtbl[37])(d3d_dev) == TWD_D3D11_FEATURE_LEVEL_11_0);
    void *ctx2 = NULL;
    ((fn_get_ctx_t)dev_vtbl[40])(d3d_dev, &ctx2);
    TWD_CHECK(ctx2 == d3d_ctx);
    TWD_CHECK(((fn_release_t)ctx_vtbl[2])(ctx2) >= 1u);

    twd_d3d11_buffer_desc_t bdesc;
    memset(&bdesc, 0, sizeof(bdesc));
    bdesc.byte_width = 256u;
    bdesc.bind_flags = 1u;
    void *vbuf = NULL;
    TWD_CHECK(((fn_create_buf_t)dev_vtbl[3])(d3d_dev, &bdesc, NULL, &vbuf) == 0 && vbuf != NULL);

    twd_d3d11_tex2d_desc_t tdesc;
    memset(&tdesc, 0, sizeof(tdesc));
    tdesc.width = 64u;
    tdesc.height = 64u;
    tdesc.format = 28u;
    void *tex = NULL;
    void *tex2 = NULL;
    void *rtv = NULL;
    TWD_CHECK(((fn_create_tex_t)dev_vtbl[5])(d3d_dev, &tdesc, NULL, &tex) == 0 && tex != NULL);
    TWD_CHECK(((fn_create_tex_t)dev_vtbl[5])(d3d_dev, &tdesc, NULL, &tex2) == 0 && tex2 != NULL);
    TWD_CHECK(((fn_create_rtv_t)dev_vtbl[9])(d3d_dev, tex, NULL, &rtv) == 0 && rtv != NULL);

    typedef int32_t (*fn_map_t)(void *, void *, uint32_t, uint32_t, uint32_t, twd_d3d11_mapped_subresource_t *);
    typedef void (*fn_unmap_t)(void *, void *, uint32_t);
    typedef void (*fn_update_sub_t)(void *, void *, uint32_t, const twd_d3d11_box_t *, const void *, uint32_t, uint32_t);
    typedef void (*fn_copy_res_t)(void *, void *, void *);
    typedef void (*fn_set_topo_t)(void *, uint32_t);
    typedef void (*fn_set_rtvs_t)(void *, uint32_t, void *const *, void *);
    typedef void (*fn_set_scissor_t)(void *, uint32_t, const twd_d3d11_rect_t *);
    typedef void (*fn_draw_idx_t)(void *, uint32_t, uint32_t, int32_t);

    twd_d3d11_mapped_subresource_t mres;
    TWD_CHECK(((fn_map_t)ctx_vtbl[14])(d3d_ctx, vbuf, 0u, 4u, 0u, &mres) == 0 && mres.data != NULL);
    memcpy(mres.data, "VTX0", 4u);
    ((fn_unmap_t)ctx_vtbl[15])(d3d_ctx, vbuf, 0u);

    uint32_t row0[64];
    for (uint32_t i = 0; i < 64u; i++) row0[i] = 0xdeadbeefu;
    uint32_t *pix_upload = (uint32_t *)malloc(64u * 64u * 4u);
    TWD_CHECK(pix_upload != NULL);
    for (uint32_t y = 0; y < 64u; y++) memcpy(pix_upload + (size_t)y * 64u, row0, sizeof(row0));
    ((fn_update_sub_t)ctx_vtbl[48])(d3d_ctx, tex, 0u, NULL, pix_upload, 64u * 4u, 0u);
    free(pix_upload);
    ((fn_copy_res_t)ctx_vtbl[47])(d3d_ctx, tex2, tex);
    TWD_CHECK(((fn_map_t)ctx_vtbl[14])(d3d_ctx, tex2, 0u, 1u, 0u, &mres) == 0 && mres.data != NULL);
    TWD_CHECK(((const uint32_t *)mres.data)[0] == 0xdeadbeefu && mres.row_pitch == 64u * 4u);
    ((fn_unmap_t)ctx_vtbl[15])(d3d_ctx, tex2, 0u);

    typedef int32_t (*fn_create_sh_t)(void *, const void *, size_t, const void *, void **);
    typedef void (*fn_set_sh_t)(void *, void *, const void *const *, uint32_t);
    /* Minimal valid DXBC container: magic 'DXBC', 16B checksum, version 1, total=56, chunks=1, off[0]=36, chunk 'SHDR' len=12, tok=VS SM5.0 (0x00010050) */
    static const uint8_t sample_dxbc_vs[56] = {
        'D','X','B','C', 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
        1,0,0,0, 56,0,0,0, 1,0,0,0, 36,0,0,0,
        'S','H','D','R', 12,0,0,0, 0x50,0x00,0x01,0x00, 3,0,0,0, 0x0e,0x00,0x00,0x3e
    };
    twd_dxbc_info_t dinfo;
    TWD_CHECK(twd_dxbc_parse(sample_dxbc_vs, sizeof(sample_dxbc_vs), &dinfo) == 1);
    TWD_CHECK(dinfo.valid_dxbc == 1 && dinfo.stage == TWD_SHADER_STAGE_VS && dinfo.version_major == 5u);

    void *vs_obj = NULL, *vs_dup = NULL, *ps_obj = NULL;
    TWD_CHECK(((fn_create_sh_t)dev_vtbl[12])(d3d_dev, sample_dxbc_vs, sizeof(sample_dxbc_vs), NULL, &vs_obj) == 0 && vs_obj != NULL);
    TWD_CHECK(((fn_create_sh_t)dev_vtbl[12])(d3d_dev, sample_dxbc_vs, sizeof(sample_dxbc_vs), NULL, &vs_dup) == 0 && vs_dup != NULL);
    static const uint8_t sample_ps_blob[8] = {'P','S','_','T','E','S','T',0};
    TWD_CHECK(((fn_create_sh_t)dev_vtbl[15])(d3d_dev, sample_ps_blob, sizeof(sample_ps_blob), NULL, &ps_obj) == 0 && ps_obj != NULL);
    ((fn_set_sh_t)ctx_vtbl[11])(d3d_ctx, vs_obj, NULL, 0u);
    ((fn_set_sh_t)ctx_vtbl[9])(d3d_ctx, ps_obj, NULL, 0u);

    twd_shader_cache_t *scache = twd_gfx_get_shader_cache(twd_d3d11_get_gfx_device(d3d_dev));
    TWD_CHECK(scache != NULL);
    twd_shader_cache_entry_t sentry;
    TWD_CHECK(twd_shader_cache_lookup(scache, dinfo.hash, &sentry) == 1 && sentry.glsl_source != NULL);
    static const uint32_t fake_spv[5] = {0x07230203u, 0x00010000u, 0u, 1u, 0u};
    TWD_CHECK(twd_shader_cache_put_spirv(scache, dinfo.hash, TWD_SHADER_STAGE_VS, fake_spv, 5u) == 0);
    TWD_CHECK(twd_shader_cache_lookup(scache, dinfo.hash, &sentry) == 1 && sentry.spirv_word_count == 5u);

    twd_d3d11_viewport_t vp = {0.0f, 0.0f, 1280.0f, 720.0f, 0.0f, 1.0f};
    twd_d3d11_rect_t sc = {0, 0, 1280, 720};
    void *rtvs[1];
    rtvs[0] = rtv;
    const float rgba[4] = {0.1f, 0.2f, 0.3f, 1.0f};
    ((fn_set_topo_t)ctx_vtbl[24])(d3d_ctx, 4u);
    ((fn_set_rtvs_t)ctx_vtbl[33])(d3d_ctx, 1u, rtvs, NULL);
    ((fn_set_vp_t)ctx_vtbl[44])(d3d_ctx, 1u, &vp);
    ((fn_set_scissor_t)ctx_vtbl[45])(d3d_ctx, 1u, &sc);
    ((fn_clear_rtv_t)ctx_vtbl[50])(d3d_ctx, rtv, rgba);
    ((fn_draw_t)ctx_vtbl[13])(d3d_ctx, 3u, 0u);
    ((fn_draw_idx_t)ctx_vtbl[12])(d3d_ctx, 6u, 0u, 0);
    TWD_CHECK(((fn_present_t)sw_vtbl[8])(dxgi_sw, 1u, 0u) == 0);
    TWD_CHECK(((fn_resize_t)sw_vtbl[13])(dxgi_sw, 2u, 1920u, 1080u, 28u, 0u) == 0);

    twd_gfx_stats_t gstats;
    twd_gfx_get_stats(twd_d3d11_get_gfx_device(d3d_dev), &gstats);
    TWD_CHECK(gstats.width == 1920u && gstats.height == 1080u);
    TWD_CHECK(gstats.frame_index == 1u && gstats.draw_calls == 2u && gstats.clear_calls == 1u);
    TWD_CHECK(gstats.map_calls == 2u && gstats.update_calls == 2u);
    TWD_CHECK(gstats.topology == 4u && gstats.bound_rtv_count == 1u && gstats.scissor_right == 1280);
    TWD_CHECK(gstats.cached_shaders == 2u && gstats.shader_cache_hits == 1ULL && gstats.shader_cache_misses == 2ULL);
    TWD_CHECK(gstats.active_buffers == 1u && gstats.active_textures == 2u);

    TWD_CHECK(((fn_release_t)(*(void *const **)ps_obj)[2])(ps_obj) == 0u);
    TWD_CHECK(((fn_release_t)(*(void *const **)vs_dup)[2])(vs_dup) == 0u);
    TWD_CHECK(((fn_release_t)(*(void *const **)vs_obj)[2])(vs_obj) == 0u);

    TWD_CHECK(((fn_release_t)(*(void *const **)rtv)[2])(rtv) == 0u);
    TWD_CHECK(((fn_release_t)(*(void *const **)tex2)[2])(tex2) == 0u);
    TWD_CHECK(((fn_release_t)(*(void *const **)tex)[2])(tex) == 0u);
    TWD_CHECK(((fn_release_t)(*(void *const **)vbuf)[2])(vbuf) == 0u);
    TWD_CHECK(((fn_release_t)dev_vtbl[2])(d3d_dev) == 0u);
    TWD_CHECK(((fn_release_t)ctx_vtbl[2])(d3d_ctx) == 0u);
    TWD_CHECK(((fn_release_t)sw_vtbl[2])(dxgi_sw) == 0u);
    twd_window_destroy(gwin);

    /* Input PAL */
    twd_gamepad_state_t pad_in, pad_out;
    memset(&pad_in, 0, sizeof(pad_in));
    TWD_CHECK(twd_input_get_gamepad_state(0u, &pad_out) != 0u);
    pad_in.buttons = TWD_PAD_A | TWD_PAD_START;
    pad_in.thumb_lx = 12345;
    twd_input_push_gamepad_state(0u, &pad_in);
    TWD_CHECK(twd_input_get_gamepad_state(0u, &pad_out) == 0u);
    TWD_CHECK(pad_out.buttons == (TWD_PAD_A | TWD_PAD_START) && pad_out.thumb_lx == 12345);
    TWD_CHECK(twd_input_set_rumble(0u, 1000u, 2000u) == 0u);
    uint16_t rl = 0u, rr = 0u;
    twd_input_get_rumble(0u, &rl, &rr);
    TWD_CHECK(rl == 1000u && rr == 2000u);
    twd_input_set_pointer(640.0f, 360.0f, 1u);
    twd_pointer_state_t pstate;
    twd_input_get_pointer(&pstate);
    TWD_CHECK(pstate.x == 640.0f && pstate.y == 360.0f && pstate.buttons == 1u);
    twd_input_set_key(0x20u, 1);
    TWD_CHECK(twd_input_key_down(0x20u) == 1);
    void *di8 = NULL;
    TWD_CHECK(twd_dinput8_create_stub(&di8) == 0 && di8 != NULL);
    TWD_CHECK(((fn_release_t)(*(void *const **)di8)[2])(di8) == 0u);

    /* Media, Audio Focus, Save Dir, COM/KV & Telemetry Stubs */
    TWD_CHECK(twd_media_startup(0x20070u, 0u) == 0 && twd_media_is_initialized() == 1);
    TWD_CHECK(twd_media_shutdown() == 0 && twd_media_is_initialized() == 0);
    twd_audio_set_focus(0);
    TWD_CHECK(twd_audio_has_focus() == 0);
    twd_audio_set_focus(1);
    TWD_CHECK(twd_audio_has_focus() == 1);

    char appdir[512];
    TWD_CHECK(twd_app_data_dir(TWD_DIR_SAVES, appdir, sizeof(appdir)) > 0);
    TWD_CHECK(twd_com_init(0u) == 0 && twd_com_is_initialized() == 1);
    void *cmem = twd_com_alloc(32u);
    TWD_CHECK(cmem != NULL);
    cmem = twd_com_realloc(cmem, 64u);
    TWD_CHECK(cmem != NULL);
    twd_com_free(cmem);
    twd_com_uninit();
    TWD_CHECK(twd_com_is_initialized() == 0);

    TWD_CHECK(twd_kv_set("Graphics", "Fullscreen", "0") == 0);
    char kv_val[32];
    TWD_CHECK(twd_kv_get("Graphics", "Fullscreen", kv_val, sizeof(kv_val)) == 1 && strcmp(kv_val, "0") == 0);
    TWD_CHECK(twd_kv_delete("Graphics", "Fullscreen") == 0);
    TWD_CHECK(twd_kv_get("Graphics", "Fullscreen", kv_val, sizeof(kv_val)) < 0);
    TWD_CHECK(twd_telemetry_enabled() == 0);
    TWD_CHECK(twd_wininet_offline_status() != 0u);
    twd_eventlog_stub("TWD4", "noop");

    /* GUID, COM IStream, Memory Status, Multi-Wait, Sockets & 2D Surface PAL */
    twd_guid_t g1, g2;
    TWD_CHECK(twd_guid_generate(&g1) == 0);
    char gstr[48];
    TWD_CHECK(twd_guid_to_string(&g1, gstr, sizeof(gstr)) == 38);
    TWD_CHECK(twd_guid_from_string(gstr, &g2) == 0);
    TWD_CHECK(memcmp(&g1, &g2, sizeof(twd_guid_t)) == 0);
    void *com_obj = (void *)&sentinel;
    TWD_CHECK(twd_com_create_instance_stub(&g1, &com_obj) != 0 && com_obj == NULL);

    twd_stream_t *st = twd_stream_create("AB", 2u);
    TWD_CHECK(st != NULL && twd_stream_size(st) == 2u);
    TWD_CHECK(twd_stream_seek(st, 0, TWD_SEEK_END) == 2);
    TWD_CHECK(twd_stream_write(st, "CD", 2u) == 2u && twd_stream_size(st) == 4u);
    TWD_CHECK(twd_stream_seek(st, 1, TWD_SEEK_SET) == 1);
    char sbuf[4] = {0};
    TWD_CHECK(twd_stream_read(st, sbuf, 3u) == 3u && memcmp(sbuf, "BCD", 3) == 0);
    TWD_CHECK(twd_stream_release(st) == 0u);

    twd_memory_status_t mst;
    TWD_CHECK(twd_memory_status(&mst) == 0 && mst.total_phys > 0ULL);

    twd_event_t ev_a, ev_b;
    TWD_CHECK(twd_event_init(&ev_a, 0, 0) == 0);
    TWD_CHECK(twd_event_init(&ev_b, 0, 0) == 0);
    twd_event_t *ev_list[2];
    ev_list[0] = &ev_a;
    ev_list[1] = &ev_b;
    TWD_CHECK(twd_wait_any(ev_list, 2u, 0u) == TWD_WAIT_TIMEOUT);
    TWD_CHECK(twd_event_set(&ev_b) == 0);
    TWD_CHECK(twd_wait_any(ev_list, 2u, 100u) == 1);
    twd_event_destroy(&ev_a);
    twd_event_destroy(&ev_b);

    TWD_CHECK(twd_lang_id() == 0x0409u);
    TWD_CHECK(twd_net_init() == 0 && twd_net_is_initialized() == 1 && twd_net_last_error() == 0);
    twd_net_shutdown();
    TWD_CHECK(twd_net_is_initialized() == 0);

    twd_surface_t *s_src = twd_surface_create(4u, 4u);
    twd_surface_t *s_dst = twd_surface_create(8u, 8u);
    TWD_CHECK(s_src != NULL && s_dst != NULL);
    twd_surface_fill(s_src, 0xff112233u);
    twd_surface_fill(s_dst, 0u);
    TWD_CHECK(twd_surface_blit(s_dst, 2u, 3u, s_src, 0u, 0u, 4u, 4u) == 0);
    TWD_CHECK(s_dst->pixels[3u * 8u + 2u] == 0xff112233u);
    twd_surface_destroy(s_src);
    twd_surface_destroy(s_dst);

    int dpix = 0, dpiy = 0;
    twd_display_dpi(&dpix, &dpiy);
    TWD_CHECK(dpix == 96 && dpiy == 96);

    twd_window_t *pwin = twd_window_create("Paint", 0, 0, 640, 480, 0u);
    TWD_CHECK(pwin != NULL && twd_window_needs_paint(pwin) == 0);
    twd_window_invalidate(pwin);
    TWD_CHECK(twd_window_needs_paint(pwin) == 1);
    twd_window_clear_paint(pwin);
    TWD_CHECK(twd_window_needs_paint(pwin) == 0);
    twd_window_destroy(pwin);

    /* Android GameActivity lifecycle, surface, dirs & touch bridge */
    int dummy_anw = 0x1234, dummy_mgr = 0x5678;
    twd_android_set_native_window(&dummy_anw);
    twd_android_set_asset_manager(&dummy_mgr);
    TWD_CHECK(twd_android_get_native_window() == &dummy_anw);
    TWD_CHECK(twd_android_get_asset_manager() == &dummy_mgr);

    twd_android_set_data_dirs("/data/user/0/twd/files", "/sdcard/Android/data/twd/files");
    char adir[256];
    TWD_CHECK(twd_android_get_data_dir(0, adir, sizeof(adir)) > 0 &&
              strcmp(adir, "/data/user/0/twd/files") == 0);
    TWD_CHECK(twd_app_data_dir(TWD_DIR_SAVES, adir, sizeof(adir)) > 0 &&
              strcmp(adir, "/sdcard/Android/data/twd/files") == 0);

    twd_android_on_touch(TWD_TOUCH_DOWN, 0, 320.0f, 180.0f);
    twd_input_get_pointer(&pstate);
    TWD_CHECK(pstate.x == 320.0f && pstate.y == 180.0f && pstate.buttons == 1u);
    TWD_CHECK(twd_window_poll_event(&ev_out) == 1 && ev_out.kind == TWD_EVT_POINTER);
    twd_android_on_touch(TWD_TOUCH_UP, 0, 320.0f, 180.0f);
    TWD_CHECK(twd_window_poll_event(&ev_out) == 1 && ev_out.kind == TWD_EVT_POINTER);

    twd_android_on_key(0x57, 1);
    TWD_CHECK(twd_input_key_down(0x57u) == 1);
    TWD_CHECK(twd_window_poll_event(&ev_out) == 1 && ev_out.kind == TWD_EVT_KEY);

    twd_android_on_focus(0);
    TWD_CHECK(twd_android_has_focus() == 0 && twd_audio_has_focus() == 0);
    twd_android_on_focus(1);
    TWD_CHECK(twd_android_has_focus() == 1 && twd_audio_has_focus() == 1);

    twd_window_t *rwin = twd_window_create("Resize", 0, 0, 800, 600, 0u);
    void *rd3d = NULL;
    TWD_CHECK(twd_d3d11_create_device_shim(rwin, 800u, 600u, NULL, &rd3d, NULL, NULL) == 0);
    twd_gfx_device_t *rgfx = twd_d3d11_get_gfx_device(rd3d);
    TWD_CHECK(twd_gfx_has_driver_symbols(rgfx) == 0);
    TWD_CHECK(twd_gfx_gpu_count(rgfx) == 0u);
    twd_android_attach_native_activity(NULL, test_attach_hook_cb);
    TWD_CHECK(g_attach_hook_ran == 1);
    char drv_name[32];
    TWD_CHECK(twd_gfx_probe_driver(rgfx, drv_name, sizeof(drv_name)) == TWD_GFX_BACKEND_NONE);
    TWD_CHECK(strcmp(drv_name, "Headless") == 0);

    static const uint8_t iid_dxgi_dev[16] = {
        0xfa, 0x77, 0xec, 0x54, 0x77, 0x13, 0xe6, 0x44,
        0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x82, 0xc0, 0x12
    };
    void *dxgi_dev = NULL;
    typedef int32_t (*fn_qi_t)(void *, const void *, void **);
    typedef int32_t (*fn_get_ad_t)(void *, void **);
    typedef int32_t (*fn_get_desc1_t)(void *, twd_dxgi_adapter_desc1_t *);
    TWD_CHECK(((fn_qi_t)(*(void *const **)rd3d)[0])(rd3d, iid_dxgi_dev, &dxgi_dev) == 0 && dxgi_dev != NULL);
    void *dxgi_ad = NULL;
    TWD_CHECK(((fn_get_ad_t)(*(void *const **)dxgi_dev)[7])(dxgi_dev, &dxgi_ad) == 0 && dxgi_ad != NULL);
    twd_dxgi_adapter_desc1_t adesc;
    TWD_CHECK(((fn_get_desc1_t)(*(void *const **)dxgi_ad)[10])(dxgi_ad, &adesc) == 0);
    char ad_utf8[64];
    TWD_CHECK(twd_utf16_to_utf8(adesc.description, -1, ad_utf8, sizeof(ad_utf8)) > 0);
    TWD_CHECK(strcmp(ad_utf8, "TWD-Final Vulkan/GLES") == 0);
    TWD_CHECK(((uint32_t (*)(void *))(*(void *const **)dxgi_ad)[2])(dxgi_ad) == 0u);
    TWD_CHECK(((uint32_t (*)(void *))(*(void *const **)dxgi_dev)[2])(dxgi_dev) == 0u);

    twd_android_on_resize(rwin, rgfx, 2400u, 1080u);
    twd_gfx_stats_t rstats;
    twd_gfx_get_stats(rgfx, &rstats);
    TWD_CHECK(rstats.width == 2400u && rstats.height == 1080u && twd_window_needs_paint(rwin) == 1);
    TWD_CHECK(twd_window_poll_event(&ev_out) == 1 && ev_out.kind == TWD_EVT_RESIZE);

    loop_test_ctx_t lctx;
    memset(&lctx, 0, sizeof(lctx));
    twd_app_callbacks_t lcb;
    lcb.on_init = test_loop_init;
    lcb.on_tick = test_loop_tick;
    lcb.on_render = test_loop_render;
    lcb.on_shutdown = test_loop_shutdown;
    lcb.user = &lctx;
    lcb.max_frames = 3u;
    twd_clear_quit();
    twd_android_on_motion_axis(0u, 0.5f, -1.0f, 0.0f, 1.0f, 0.5f, 1.0f, TWD_PAD_A);
    TWD_CHECK(twd_input_get_gamepad_state(0u, &pad_out) == 0u);
    TWD_CHECK(pad_out.buttons == TWD_PAD_A && pad_out.thumb_ly == -32767 && pad_out.right_trigger == 255u);

    twd_file_t af;
    TWD_CHECK(twd_file_open("twd_asset_test.tmp", TWD_FILE_OPEN_WRITE | TWD_FILE_CREATE, &af) == 0);
    TWD_CHECK(twd_file_write(&af, "LUA", 3) == 3);
    TWD_CHECK(twd_file_close(&af) == 0);
    size_t asz = 0u;
    char *adata = (char *)twd_asset_read_alloc("twd_asset_test.tmp", &asz);
    TWD_CHECK(adata != NULL && asz == 3u && strcmp(adata, "LUA") == 0);
    twd_asset_free(adata);
    TWD_CHECK(twd_file_delete("twd_asset_test.tmp") == 0);

    char raw_oodle[5] = {0};
    TWD_CHECK(twd_oodle_is_available() == 0);
    TWD_CHECK(twd_oodle_decompress("TWD!", 4u, raw_oodle, 4u) == 4 && strcmp(raw_oodle, "TWD!") == 0);
    twd_oodle_shutdown();

    /* TTArchive2 container header, NCTT/ZCTT/ECTT TOC reader, mount fallback & Video PAL */
    static const uint8_t nctt_hdr[12] = {
        'N','C','T','T', 0x00,0x10,0x00,0x00, 0,0,0,0
    };
    twd_ttarch2_header_t tah;
    TWD_CHECK(twd_ttarch2_parse_header(nctt_hdr, sizeof(nctt_hdr), &tah) == 0);
    TWD_CHECK(tah.container_kind == TWD_TTARCH2_NCTT && tah.encrypted == 0 &&
              tah.compressed == 0 && tah.payload_size == 0x1000ULL && tah.header_size == 12u);
    static const uint8_t zctt_hdr[28] = {
        'Z','C','T','T', 0x00,0x00,0x01,0x00, 1,0,0,0,
        0x1C,0,0,0, 0,0,0,0, 0x3C,0,0,0, 0,0,0,0
    };
    TWD_CHECK(twd_ttarch2_parse_header(zctt_hdr, sizeof(zctt_hdr), &tah) == 0);
    TWD_CHECK(tah.container_kind == TWD_TTARCH2_ZCTT && tah.encrypted == 0 &&
              tah.compressed == 1 && tah.chunk_size == 0x10000u &&
              tah.chunk_count == 1u && tah.payload_size == 0x20ULL);
    static const uint8_t ectt_hdr[16] = {
        'e','C','T','T', 1,0,0,0, 0x20,0,0,0, 0,0,0,0
    };
    TWD_CHECK(twd_ttarch2_parse_header(ectt_hdr, sizeof(ectt_hdr), &tah) == 0);
    TWD_CHECK(tah.container_kind == TWD_TTARCH2_ECTT && tah.encrypted == 1 &&
              tah.compressed == 1 && tah.compress_mode == 1u && tah.chunk_size == 0x20u);

    /* Build synthetic TTA4 logical payload: 2 entries ("scripts/_boot.lua", "config\\prefs.prop") */
    static const char s_boot_lua[] = "print('boot_ok')";
    static const char s_prefs[] = "volume=0.8";
    static const char n_tab[] = "scripts/_boot.lua\0config\\prefs.prop\0";
    enum {
        TOC_ENTRIES = 2,
        NAMES_SZ = sizeof(n_tab) - 1,
        DATA_BASE = 12 + TOC_ENTRIES * 28 + NAMES_SZ,
        BOOT_LEN = sizeof(s_boot_lua) - 1,
        PREFS_LEN = sizeof(s_prefs) - 1,
        LOGICAL_SZ = DATA_BASE + BOOT_LEN + PREFS_LEN
    };
    uint8_t logical_tt[LOGICAL_SZ];
    memset(logical_tt, 0, sizeof(logical_tt));
    ttarch_wr_u32(logical_tt + 0u, TWD_TTARCH2_TOC_TTA4);
    ttarch_wr_u32(logical_tt + 4u, (uint32_t)NAMES_SZ);
    ttarch_wr_u32(logical_tt + 8u, (uint32_t)TOC_ENTRIES);
    /* Entry 0 */
    ttarch_wr_u64(logical_tt + 12u + 0u, 0x1111222233334444ULL);
    ttarch_wr_u64(logical_tt + 12u + 8u, 0ULL);
    ttarch_wr_u32(logical_tt + 12u + 16u, (uint32_t)BOOT_LEN);
    ttarch_wr_u32(logical_tt + 12u + 20u, 0u);
    ttarch_wr_u16(logical_tt + 12u + 24u, 0u);
    ttarch_wr_u16(logical_tt + 12u + 26u, 0u);
    /* Entry 1 */
    ttarch_wr_u64(logical_tt + 40u + 0u, 0x5555666677778888ULL);
    ttarch_wr_u64(logical_tt + 40u + 8u, (uint64_t)BOOT_LEN);
    ttarch_wr_u32(logical_tt + 40u + 16u, (uint32_t)PREFS_LEN);
    ttarch_wr_u32(logical_tt + 40u + 20u, 0u);
    ttarch_wr_u16(logical_tt + 40u + 24u, 0u);
    ttarch_wr_u16(logical_tt + 40u + 26u, 18u);
    memcpy(logical_tt + 12u + 56u, n_tab, NAMES_SZ);
    memcpy(logical_tt + DATA_BASE, s_boot_lua, BOOT_LEN);
    memcpy(logical_tt + DATA_BASE + BOOT_LEN, s_prefs, PREFS_LEN);

    /* 1. NCTT archive file + mount fallback */
    uint8_t nctt_blob[12 + LOGICAL_SZ];
    memcpy(nctt_blob, "NCTT", 4u);
    ttarch_wr_u64(nctt_blob + 4u, (uint64_t)LOGICAL_SZ);
    memcpy(nctt_blob + 12u, logical_tt, LOGICAL_SZ);

    twd_file_t ttf;
    TWD_CHECK(twd_file_open("twd_synth_test.ttarch2", TWD_FILE_OPEN_WRITE | TWD_FILE_CREATE, &ttf) == 0);
    TWD_CHECK(twd_file_write(&ttf, nctt_blob, sizeof(nctt_blob)) == (int64_t)sizeof(nctt_blob));
    TWD_CHECK(twd_file_close(&ttf) == 0);

    twd_ttarch2_archive_t *arch = twd_ttarch2_open("twd_synth_test.ttarch2");
    TWD_CHECK(arch != NULL);
    TWD_CHECK(twd_ttarch2_container_kind(arch) == TWD_TTARCH2_NCTT);
    TWD_CHECK(twd_ttarch2_toc_magic(arch) == TWD_TTARCH2_TOC_TTA4);
    TWD_CHECK(twd_ttarch2_entry_count(arch) == 2u);
    uint32_t found_idx = 99u;
    twd_ttarch2_entry_t te;
    TWD_CHECK(twd_ttarch2_find(arch, "CONFIG/PREFS.PROP", &found_idx, &te) == 0 &&
              found_idx == 1u && te.size == (uint32_t)PREFS_LEN);
    TWD_CHECK(twd_ttarch2_find_crc64(arch, 0x1111222233334444ULL, &found_idx, NULL) == 0 &&
              found_idx == 0u);

    TWD_CHECK(twd_asset_mount_ttarch2(arch) == 0);
    size_t boot_sz = 0u;
    char *boot_txt = (char *)twd_asset_read_alloc("SCRIPTS\\_BOOT.LUA", &boot_sz);
    TWD_CHECK(boot_txt != NULL && boot_sz == (size_t)BOOT_LEN &&
              strcmp(boot_txt, s_boot_lua) == 0);
    twd_asset_free(boot_txt);
    twd_ttarch2_close(arch);
    TWD_CHECK(twd_file_delete("twd_synth_test.ttarch2") == 0);

    /* 2. ZCTT multi-chunk container spanning TOC + payloads across 32-byte chunks */
    enum {
        TEST_CHUNK_SZ = 32u,
        TEST_N_CHUNKS = (LOGICAL_SZ + TEST_CHUNK_SZ - 1u) / TEST_CHUNK_SZ,
        ZCTT_HDR_SZ = 12u + (TEST_N_CHUNKS + 1u) * 8u
    };
    uint8_t zctt_blob[ZCTT_HDR_SZ + LOGICAL_SZ];
    memcpy(zctt_blob, "ZCTT", 4u);
    ttarch_wr_u32(zctt_blob + 4u, TEST_CHUNK_SZ);
    ttarch_wr_u32(zctt_blob + 8u, TEST_N_CHUNKS);
    for (uint32_t ci = 0u; ci < TEST_N_CHUNKS; ++ci) {
        uint64_t off = (uint64_t)ZCTT_HDR_SZ + (uint64_t)ci * TEST_CHUNK_SZ;
        ttarch_wr_u64(zctt_blob + 12u + (size_t)ci * 8u, off);
    }
    ttarch_wr_u64(zctt_blob + 12u + (size_t)TEST_N_CHUNKS * 8u, (uint64_t)(ZCTT_HDR_SZ + LOGICAL_SZ));
    memcpy(zctt_blob + ZCTT_HDR_SZ, logical_tt, LOGICAL_SZ);

    twd_ttarch2_archive_t *zarch = twd_ttarch2_open_memory(zctt_blob, sizeof(zctt_blob));
    TWD_CHECK(zarch != NULL && twd_ttarch2_container_kind(zarch) == TWD_TTARCH2_ZCTT);
    TWD_CHECK(twd_ttarch2_find(zarch, "config/prefs.prop", &found_idx, NULL) == 0);
    size_t pr_sz = 0u;
    char *pr_txt = (char *)twd_ttarch2_read_entry_alloc(zarch, found_idx, &pr_sz);
    TWD_CHECK(pr_txt != NULL && pr_sz == (size_t)PREFS_LEN && strcmp(pr_txt, s_prefs) == 0);
    twd_ttarch2_free(pr_txt);
    twd_ttarch2_close(zarch);

    /* 3. ECTT encrypted multi-chunk container via decrypt callback */
    uint8_t ectt_blob[ZCTT_HDR_SZ + LOGICAL_SZ];
    memcpy(ectt_blob, zctt_blob, sizeof(ectt_blob));
    memcpy(ectt_blob, "ECTT", 4u);
    for (uint32_t ci = 0u; ci < TEST_N_CHUNKS; ++ci) {
        size_t pos = (size_t)ZCTT_HDR_SZ + (size_t)ci * TEST_CHUNK_SZ;
        size_t clen = (pos + TEST_CHUNK_SZ <= sizeof(ectt_blob))
                          ? TEST_CHUNK_SZ
                          : (sizeof(ectt_blob) - pos);
        synthetic_xor_decrypt(ci, ectt_blob + pos, clen, (void *)(uintptr_t)0x5Au);
    }
    TWD_CHECK(twd_ttarch2_open_memory(ectt_blob, sizeof(ectt_blob)) == NULL);
    twd_ttarch2_set_decrypt_callback(synthetic_xor_decrypt, (void *)(uintptr_t)0x5Au);
    twd_ttarch2_archive_t *earch = twd_ttarch2_open_memory(ectt_blob, sizeof(ectt_blob));
    TWD_CHECK(earch != NULL && twd_ttarch2_container_kind(earch) == TWD_TTARCH2_ECTT);
    char *eb_txt = (char *)twd_ttarch2_read_entry_alloc(earch, 0u, &boot_sz);
    TWD_CHECK(eb_txt != NULL && boot_sz == (size_t)BOOT_LEN && strcmp(eb_txt, s_boot_lua) == 0);
    twd_ttarch2_free(eb_txt);
    twd_ttarch2_close(earch);
    twd_ttarch2_set_decrypt_callback(NULL, NULL);

    /* 4. Directory auto-mount helper (twd_ttarch2_mount_dir + unmount_all cleanup) */
    TWD_CHECK(twd_mkdir("twd_synth_dir") == 0);
    twd_file_t dir_tf;
    TWD_CHECK(twd_file_open("twd_synth_dir/pack0.ttarch2", TWD_FILE_OPEN_WRITE | TWD_FILE_CREATE, &dir_tf) == 0);
    TWD_CHECK(twd_file_write(&dir_tf, nctt_blob, sizeof(nctt_blob)) == (int64_t)sizeof(nctt_blob));
    TWD_CHECK(twd_file_close(&dir_tf) == 0);
    TWD_CHECK(twd_ttarch2_mount_dir("twd_synth_dir") == 1);
    boot_txt = (char *)twd_asset_read_alloc("scripts/_boot.lua", &boot_sz);
    TWD_CHECK(boot_txt != NULL && boot_sz == (size_t)BOOT_LEN && strcmp(boot_txt, s_boot_lua) == 0);
    twd_asset_free(boot_txt);
    twd_asset_unmount_all_ttarch2();
    TWD_CHECK(twd_file_delete("twd_synth_dir/pack0.ttarch2") == 0);
    TWD_CHECK(twd_rmdir("twd_synth_dir") == 0);

    /* 4b. Telltale ECMA-182 CRC64, CRC-only archive lookup, and MetaStream parser */
    TWD_CHECK(twd_crc64(0ULL, "CommonNV.bank") == 0x55a6565491980cafULL);
    TWD_CHECK(twd_crc64(0ULL, "commonnv.bank") == 0x55a6565491980cafULL);
    TWD_CHECK(twd_crc64(0ULL, "COMMONNV.BANK") == 0x55a6565491980cafULL);
    uint8_t crc_only_arch[12 + 12 + 28 + 4];
    memset(crc_only_arch, 0, sizeof(crc_only_arch));
    memcpy(crc_only_arch, "NCTT", 4u);
    ttarch_wr_u64(crc_only_arch + 4u, 12u + 28u + 4u);
    ttarch_wr_u32(crc_only_arch + 12u + 0u, TWD_TTARCH2_TOC_TTA4);
    ttarch_wr_u32(crc_only_arch + 12u + 4u, 0u);
    ttarch_wr_u32(crc_only_arch + 12u + 8u, 1u);
    ttarch_wr_u64(crc_only_arch + 24u + 0u, twd_crc64(0ULL, "prefs/menu.prop"));
    ttarch_wr_u32(crc_only_arch + 24u + 16u, 4u);
    memcpy(crc_only_arch + 52u, "PROP", 4u);
    twd_ttarch2_archive_t *carch = twd_ttarch2_open_memory(crc_only_arch, sizeof(crc_only_arch));
    TWD_CHECK(carch != NULL);
    TWD_CHECK(twd_ttarch2_find(carch, "PREFS\\MENU.PROP", &found_idx, NULL) == 0 && found_idx == 0u);
    size_t c_sz = 0u;
    char *c_buf = (char *)twd_ttarch2_read_entry_alloc(carch, found_idx, &c_sz);
    TWD_CHECK(c_buf != NULL && c_sz == 4u && strcmp(c_buf, "PROP") == 0);
    twd_ttarch2_free(c_buf);
    twd_ttarch2_close(carch);

    static const uint8_t msv6_hdr[20] = {
        '6','V','S','M', 0x40,0,0,0, 0x10,0,0,0, 0x20,0,0,0x80, 2,0,0,0
    };
    twd_metastream_header_t mh;
    TWD_CHECK(twd_metastream_parse_header(msv6_hdr, sizeof(msv6_hdr), &mh) == 0);
    TWD_CHECK(mh.kind == TWD_METASTREAM_MSV6 && mh.version == 6u &&
              mh.default_size == 0x40u && mh.debug_size == 0x10u &&
              mh.async_size == 0x20u && mh.async_aligned == 1u &&
              mh.type_count == 2u && mh.payload_offset == 44u);
    static const uint8_t msv4_hdr[16] = {
        '4','V','S','M', 0x08,0,0,0, 0x04,0,0,0, 1,0,0,0
    };
    TWD_CHECK(twd_metastream_parse_header(msv4_hdr, sizeof(msv4_hdr), &mh) == 0);
    TWD_CHECK(mh.kind == TWD_METASTREAM_MSV4 && mh.version == 4u && mh.payload_offset == 28u);

    /* 5. Audio & FMOD Studio / Core PAL */
    TWD_CHECK((twd_audio_init(NULL, NULL) & TWD_AUDIO_CAP_MIXER) != 0);
    twd_audio_system_t *asys = twd_audio_system_create();
    TWD_CHECK(asys != NULL);
    TWD_CHECK(twd_audio_system_initialize(asys, 64u, 48000u, 0u) == 0);
    static const uint8_t fake_bank[16] = {'R','I','F','F', 8,0,0,0, 'F','E','V',' ', 1,0,0,0};
    twd_audio_bank_t *abank = twd_audio_load_bank_memory(asys, "Master.bank", fake_bank, sizeof(fake_bank));
    TWD_CHECK(abank != NULL && twd_audio_bank_is_valid(abank) == 1 && twd_audio_bank_count(asys) == 1u);
    twd_audio_bus_t *mbus = twd_audio_get_bus(asys, "bus:/Music");
    TWD_CHECK(mbus != NULL && twd_audio_bus_set_volume(mbus, 0.5f) == 0);
    twd_audio_event_desc_t *ed = twd_audio_register_event(asys, "event:/Menu/Theme", 200u, 1, "bus:/Music");
    TWD_CHECK(ed != NULL);
    twd_audio_event_instance_t *einst = twd_audio_create_instance(asys, ed);
    TWD_CHECK(einst != NULL && twd_audio_instance_start(einst) == 0);
    TWD_CHECK(twd_audio_instance_set_parameter(einst, "Tension", 0.75f) == 0);
    float pval = 0.0f;
    TWD_CHECK(twd_audio_instance_get_parameter(einst, "Tension", &pval) == 0 && pval == 0.75f);
    TWD_CHECK(twd_audio_system_update(asys, 100u) == 0);
    TWD_CHECK(twd_audio_instance_get_timeline_ms(einst) == 100u &&
              twd_audio_instance_get_state(einst) == TWD_AUDIO_PLAYING);
    TWD_CHECK(twd_audio_system_update(asys, 100u) == 0);
    TWD_CHECK(twd_audio_instance_get_timeline_ms(einst) == 200u &&
              twd_audio_instance_get_state(einst) == TWD_AUDIO_STOPPED);
    twd_audio_instance_release(einst);

    static const int16_t mono_pcm[4] = {1000, -1000, 2000, -2000};
    twd_audio_sound_t *asnd = twd_audio_create_sound_pcm16(asys, mono_pcm, 4u, 1u, 48000u, 0);
    TWD_CHECK(asnd != NULL);
    twd_audio_channel_t *ach = twd_audio_play_sound(asys, asnd, mbus, 0);
    TWD_CHECK(ach != NULL && twd_audio_channel_is_playing(ach) == 1);
    int16_t mix_out[8] = {0};
    TWD_CHECK(twd_audio_mix_pcm_i16(asys, mix_out, 4u) == 4u);
    TWD_CHECK(mix_out[0] == 500 && mix_out[1] == 500 && mix_out[4] == 1000 && mix_out[5] == 1000);
    TWD_CHECK(twd_audio_system_mixer_suspend(asys) == 0 && twd_audio_system_is_suspended(asys) == 1);
    TWD_CHECK(twd_audio_system_mixer_resume(asys) == 0 && twd_audio_system_is_suspended(asys) == 0);
    TWD_CHECK(twd_audio_bank_event_count(abank) == 0u);
    TWD_CHECK(twd_audio_play_bank_event(asys, abank, 0u, 1.0f) == -1);
    {
        static const uint8_t k_test_wav[52] = {
            'R','I','F','F', 44,0,0,0, 'W','A','V','E', 'f','m','t',' ',
            16,0,0,0, 1,0, 1,0, 0x80,0xbb,0,0, 0x00,0x77,1,0, 2,0, 16,0,
            'd','a','t','a', 8,0,0,0, 0,0, 0,0, 0,0, 0,0
        };
        TWD_CHECK(twd_audio_play_fsb_memory(asys, "line.wav", k_test_wav, sizeof(k_test_wav), 0.75f) == 0);
        TWD_CHECK(twd_audio_voice_play_count(asys) == 1u);
    }
    {
        /* Embedded RIFF('FEV ') -> 'SND ' -> 'FSB5' PCM16 (mode=2, 48kHz mono, 4 samples) */
        static const uint8_t k_test_bank_pcm16[96] = {
            'R','I','F','F', 88,0,0,0, 'F','E','V',' ',
            'S','N','D',' ', 76,0,0,0,
            'F','S','B','5', 1,0,0,0, 1,0,0,0, 8,0,0,0, 0,0,0,0, 8,0,0,0,
            2,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
            0,0,0,0, 0,0,0,0,
            /* Sample hdr (8 bytes): has_extra=0, fidx=9 (48kHz -> 9<<1 = 0x12), ch=1, off=0, cnt=4 (4<<34) */
            0x12,0,0,0, 0x10,0,0,0,
            /* 4 mono int16 samples: 4000, -4000, 8000, -8000 */
            0xa0,0x0f, 0x60,0xf0, 0x40,0x1f, 0xc0,0xe0
        };
        twd_audio_bank_t *pbank = twd_audio_load_bank_memory(
            asys, "Pcm16.bank", k_test_bank_pcm16, sizeof(k_test_bank_pcm16));
        TWD_CHECK(pbank != NULL && twd_audio_bank_event_count(pbank) == 1u);
        TWD_CHECK(twd_audio_play_bank_event(asys, pbank, 0u, 0.5f) == 0);
        int16_t bank_mix[8] = {0};
        TWD_CHECK(twd_audio_mix_pcm_i16(asys, bank_mix, 4u) == 4u);
        TWD_CHECK(bank_mix[0] == 2000 && bank_mix[1] == 2000 && bank_mix[4] == 4000 && bank_mix[5] == 4000);
        TWD_CHECK(twd_audio_bank_unload(pbank) == 0);

        TWD_CHECK(twd_audio_play_fsb_memory(asys, "pcm16.fsb",
                  k_test_bank_pcm16 + 20u, sizeof(k_test_bank_pcm16) - 20u, 0.25f) == 0);
        if ((twd_audio_backend_caps() & TWD_AUDIO_CAP_FMOD_CORE) == 0) {
            int16_t fsb_mix[8] = {0};
            TWD_CHECK(twd_audio_mix_pcm_i16(asys, fsb_mix, 4u) == 4u);
            TWD_CHECK(fsb_mix[0] == 1000 && fsb_mix[1] == 1000);
        }
        TWD_CHECK(twd_audio_output_is_active(NULL) == 0);
        TWD_CHECK(twd_audio_output_pump(NULL) == -1);
        twd_audio_output_stop(NULL);
    }
    TWD_CHECK(twd_audio_bank_unload(abank) == 0 && twd_audio_bank_count(asys) == 0u);
    twd_audio_sound_release(asnd);
    twd_audio_system_release(asys);
    twd_audio_shutdown();

    TWD_CHECK(twd_gfx_has_gl_dispatch(rgfx) == 0);
    TWD_CHECK(twd_gfx_gl_compile_glsl(rgfx, TWD_SHADER_STAGE_VS, "void main(){}") == 0u);
    twd_video_player_t *vp_pl = twd_video_create(rgfx);
    TWD_CHECK(vp_pl != NULL);
    TWD_CHECK(twd_video_set_source(vp_pl, "intro.mp4") == 0);
    TWD_CHECK(twd_video_play(vp_pl) == 0);
    TWD_CHECK(twd_video_set_volume(vp_pl, 0.5) == 0);
    int64_t pts_ns = 0;
    TWD_CHECK(twd_video_tick(vp_pl, &pts_ns) == 0);
    uint32_t vw = 0u, vh = 0u;
    twd_video_get_size(vp_pl, &vw, &vh);
    TWD_CHECK(vw == 1920u && vh == 1080u && twd_video_get_duration(vp_pl) == 0.0);
    TWD_CHECK(twd_video_transfer_frame(vp_pl, NULL) == 0);
    TWD_CHECK(twd_video_pause(vp_pl) == 0);
    twd_video_destroy(vp_pl);

    TWD_CHECK(twd_android_run_frame_loop(rwin, rgfx, &lcb) == 3ULL);
    TWD_CHECK(lctx.inited == 1 && lctx.ticks == 3 && lctx.renders == 3 && lctx.shutdown == 1);

    /* Synthetic MSV6 + PropertySet binary parser test */
    {
        uint8_t pbuf[512];
        memset(pbuf, 0, sizeof(pbuf));
        /* MSV6 header: magic(4) + def_sz(4) + dbg_sz(4) + async_sz(4) + type_cnt(4) = 20 */
        memcpy(pbuf, "6VSM", 4u);
        size_t o = 20u;
        /* PropertySet header: mPropVersion=2, mPropertyFlags=0x15 */
        pbuf[o++] = 2u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        pbuf[o++] = 0x15u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        /* body_block_size placeholder */
        size_t blk_sz_off = o;
        o += 4u;
        size_t blk_start = o;

        /* 1 parent CRC */
        pbuf[o++] = 1u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        uint64_t par_crc = twd_crc64(0ULL, "base.prop");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((par_crc >> (s * 8)) & 0xFFu);

        /* 4 type groups: bool, int32, String, Vector2 */
        pbuf[o++] = 4u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;

        /* Group 1: bool ("Windowed" = 1) */
        uint64_t t_bool = twd_crc64(0ULL, "bool");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((t_bool >> (s * 8)) & 0xFFu);
        pbuf[o++] = 1u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        uint64_t k_win = twd_crc64(0ULL, "Windowed");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((k_win >> (s * 8)) & 0xFFu);
        pbuf[o++] = 1u;

        /* Group 2: int32 ("FX Brush Quality" = -7) */
        uint64_t t_i32 = twd_crc64(0ULL, "int32");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((t_i32 >> (s * 8)) & 0xFFu);
        pbuf[o++] = 1u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        uint64_t k_q = twd_crc64(0ULL, "FX Brush Quality");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((k_q >> (s * 8)) & 0xFFu);
        uint32_t qi = (uint32_t)(int32_t)-7;
        for (int s = 0; s < 4; ++s) pbuf[o++] = (uint8_t)((qi >> (s * 8)) & 0xFFu);

        /* Group 3: String ("Project" = "WD4") */
        uint64_t t_str = twd_crc64(0ULL, "String");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((t_str >> (s * 8)) & 0xFFu);
        pbuf[o++] = 1u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        uint64_t k_pr = twd_crc64(0ULL, "Project");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((k_pr >> (s * 8)) & 0xFFu);
        pbuf[o++] = 3u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        pbuf[o++] = 'W'; pbuf[o++] = 'D'; pbuf[o++] = '4';

        /* Group 4: Vector2 ("Window Size" = 1920.0f, 1080.0f) */
        uint64_t t_v2 = twd_crc64(0ULL, "Vector2");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((t_v2 >> (s * 8)) & 0xFFu);
        pbuf[o++] = 1u; pbuf[o++] = 0u; pbuf[o++] = 0u; pbuf[o++] = 0u;
        uint64_t k_ws = twd_crc64(0ULL, "Window Size");
        for (int s = 0; s < 8; ++s) pbuf[o++] = (uint8_t)((k_ws >> (s * 8)) & 0xFFu);
        float vx = 1920.0f, vy = 1080.0f;
        memcpy(pbuf + o, &vx, 4u); o += 4u;
        memcpy(pbuf + o, &vy, 4u); o += 4u;

        uint32_t blk_sz = (uint32_t)(o - blk_start);
        for (int s = 0; s < 4; ++s) pbuf[blk_sz_off + s] = (uint8_t)((blk_sz >> (s * 8)) & 0xFFu);
        uint32_t def_sz = (uint32_t)(o - 20u);
        for (int s = 0; s < 4; ++s) pbuf[4u + s] = (uint8_t)((def_sz >> (s * 8)) & 0xFFu);

        twd_propset_t ps;
        TWD_CHECK(twd_propset_parse_memory(pbuf, o, &ps) == 0);
        TWD_CHECK(ps.prop_version == 2 && ps.prop_flags == 0x15u);
        TWD_CHECK(ps.parent_count == 1u && ps.parent_crcs[0] == par_crc);
        TWD_CHECK(ps.entry_count == 4u && ps.truncated == 0);
        TWD_CHECK(twd_propset_get_bool(&ps, "Windowed", 0) == 1);
        TWD_CHECK(twd_propset_get_i32(&ps, "FX Brush Quality", 0) == -7);
        TWD_CHECK(strcmp(twd_propset_get_str(&ps, "Project", ""), "WD4") == 0);
        float rx = 0.0f, ry = 0.0f;
        TWD_CHECK(twd_propset_get_vec2(&ps, "Window Size", &rx, &ry) == 0);
        TWD_CHECK(rx == 1920.0f && ry == 1080.0f);
        TWD_CHECK(twd_propset_get_i32(&ps, "Missing", 99) == 99);
        twd_propset_free(&ps);

        /* Truncated buffer negative test */
        TWD_CHECK(twd_propset_parse_memory(pbuf, 20u, &ps) != 0);
        TWD_CHECK(twd_propset_parse_memory(pbuf, o - 4u, &ps) != 0);
    }

    /* Telltale Lua 5.2 chunk unwrapper + bytecode/text VM test */
    {
        static const uint8_t s_xor_key = 0x5Au;
        /* Helper block encoded via XOR callback in memory */
        uint8_t bc[256];
        memset(bc, 0, sizeof(bc));
        size_t bi = 0u;
        /* Header verified at 0x1409670a0: "\x1bLua", 0x52, 0, 1, 4, 4, 4, 4, 0, tail */
        memcpy(bc + bi, "\x1bLua\x52\x00\x01\x04\x04\x04\x04\x00\x19\x93\r\n\x1a\n", 18u);
        bi += 18u;
        /* Proto: linedef(4), lastlinedef(4), numparams(1), is_vararg(1), maxstacksize(1) */
        bi += 8u;
        bc[bi++] = 0u; bc[bi++] = 1u; bc[bi++] = 4u;
        /* 5 instructions:
         * 0: GETTABUP R0, U0, RK(K0)  [op=6, A=0, B=0, C=256]
         * 1: LOADK    R1, K1          [op=1, A=1, Bx=1]
         * 2: CALL     R0, 2, 1        [op=29, A=0, B=2, C=1]
         * 3: SETTABUP U0, RK(K2), RK(K3) [op=8, A=0, B=258, C=259]
         * 4: RETURN   R0, 1           [op=31, A=0, B=1]
         */
        bc[bi++] = 5u; bc[bi++] = 0u; bc[bi++] = 0u; bc[bi++] = 0u;
        uint32_t insns[5] = {
            6u | (0u << 6u) | (0u << 23u) | (0x100u << 14u),
            1u | (1u << 6u) | (1u << 14u),
            29u | (0u << 6u) | (2u << 23u) | (1u << 14u),
            8u | (0u << 6u) | (0x102u << 23u) | (0x103u << 14u),
            31u | (0u << 6u) | (1u << 23u)
        };
        for (int ii = 0; ii < 5; ++ii) {
            uint32_t iv = insns[ii];
            bc[bi++] = (uint8_t)(iv & 0xFFu);
            bc[bi++] = (uint8_t)((iv >> 8u) & 0xFFu);
            bc[bi++] = (uint8_t)((iv >> 16u) & 0xFFu);
            bc[bi++] = (uint8_t)((iv >> 24u) & 0xFFu);
        }
        /* 4 constants: "ResourceSetEnable", "Boot", "GameScore", 42.5f */
        bc[bi++] = 4u; bc[bi++] = 0u; bc[bi++] = 0u; bc[bi++] = 0u;
        bc[bi++] = 4u; /* LUA_TSTRING */
        bc[bi++] = 18u; bc[bi++] = 0u; bc[bi++] = 0u; bc[bi++] = 0u;
        memcpy(bc + bi, "ResourceSetEnable", 18u); bi += 18u;
        bc[bi++] = 4u;
        bc[bi++] = 5u; bc[bi++] = 0u; bc[bi++] = 0u; bc[bi++] = 0u;
        memcpy(bc + bi, "Boot", 5u); bi += 5u;
        bc[bi++] = 4u;
        bc[bi++] = 10u; bc[bi++] = 0u; bc[bi++] = 0u; bc[bi++] = 0u;
        memcpy(bc + bi, "GameScore", 10u); bi += 10u;
        bc[bi++] = 3u; /* LUA_TNUMBER (float) */
        float fscore = 42.5f;
        memcpy(bc + bi, &fscore, 4u); bi += 4u;
        /* sizep=0, sizeupvalues=0, debug(source=0, nlines=0, nloc=0, nup=0) */
        for (int z = 0; z < 6; ++z) {
            bc[bi++] = 0u; bc[bi++] = 0u; bc[bi++] = 0u; bc[bi++] = 0u;
        }

        twd_lua_vm_t *lvm = twd_lua_vm_create();
        TWD_CHECK(lvm != NULL);
        TWD_CHECK(twd_lua_vm_exec_buffer(lvm, bc, bi, "boot_bc.lua") == 0);
        TWD_CHECK(twd_lua_vm_last_chunk_kind(lvm) == TWD_LUA_CHUNK_BYTECODE);
        const twd_lua_val_t *gv = twd_lua_vm_get_global(lvm, "GameScore");
        TWD_CHECK(gv != NULL && gv->kind == TWD_LUA_T_NUM && gv->u.num == 42.5f);
        char lkv[16];
        TWD_CHECK(twd_kv_get("lua.resource_set", "Boot", lkv, sizeof(lkv)) == 1 && strcmp(lkv, "1") == 0);

        /* Test text chunk + RenderSetTextureQuality */
        static const char s_txt[] =
            "-- boot text\n"
            "RenderSetTextureQuality(3)\n"
            "LocalFlag = true\n";
        TWD_CHECK(twd_lua_vm_exec_buffer(lvm, s_txt, sizeof(s_txt) - 1u, "boot_txt.lua") == 0);
        TWD_CHECK(twd_lua_vm_last_chunk_kind(lvm) == TWD_LUA_CHUNK_TEXT);
        TWD_CHECK(twd_kv_get("lua.render", "texture_quality", lkv, sizeof(lkv)) == 1 && strcmp(lkv, "3") == 0);
        const twd_lua_val_t *fv = twd_lua_vm_get_global(lvm, "LocalFlag");
        TWD_CHECK(fv != NULL && fv->kind == TWD_LUA_T_BOOL && fv->u.b == 1);

        /* Missing decrypt callback on \x1bLEn returns -2 and reports TWD_LUA_CHUNK_LEN */
        uint8_t len_chunk[256];
        memcpy(len_chunk, bc, bi);
        len_chunk[2] = 'E'; len_chunk[3] = 'n';
        twd_lua_set_decrypt_callback(NULL, NULL);
        TWD_CHECK(twd_lua_vm_exec_buffer(lvm, len_chunk, bi, "enc.lua") == -2);
        TWD_CHECK(twd_lua_vm_last_chunk_kind(lvm) == TWD_LUA_CHUNK_LEN);
        TWD_CHECK(s_xor_key == 0x5Au);

        twd_lua_vm_destroy(lvm);
    }

    {
        /* Test T3Texture (.d3dtx) MSV6 parser, DXT1/DXT5/ARGB8 decode, and gfx upload */
        twd_gfx_device_t *gfx_dev = twd_d3d11_get_gfx_device(rd3d);
        TWD_CHECK(gfx_dev != NULL);

        uint8_t dxt1_pkt[512];
        memset(dxt1_pkt, 0, sizeof(dxt1_pkt));
        size_t o = 0u;
        memcpy(dxt1_pkt + o, "6VSM", 4u); o += 4u;
        size_t def_off = o; o += 4u;
        o += 4u; /* debug_size = 0 */
        size_t async_off = o; o += 4u;
        dxt1_pkt[o++] = 0u; dxt1_pkt[o++] = 0u; dxt1_pkt[o++] = 0u; dxt1_pkt[o++] = 0u; /* 0 types */
        size_t def_start = o;
        dxt1_pkt[o++] = 9u; o += 3u; /* mVersion = 9 */
        /* mSamplerState (block_size=8, data=0) */
        dxt1_pkt[o++] = 8u; o += 3u; o += 4u;
        /* mPlatform = 2 */
        dxt1_pkt[o++] = 2u; o += 3u;
        /* mName ("ui_splash", len=9, block_size=4+4+9=17) */
        dxt1_pkt[o++] = 17u; o += 3u;
        dxt1_pkt[o++] = 9u; o += 3u;
        memcpy(dxt1_pkt + o, "ui_splash", 9u); o += 9u;
        /* mImportName ("", block_size=8) */
        dxt1_pkt[o++] = 8u; o += 3u; o += 4u;
        /* mImportScale (1.0f), mbHasProps (0) */
        { float one = 1.0f; memcpy(dxt1_pkt + o, &one, 4u); o += 4u; }
        dxt1_pkt[o++] = 0u;
        /* mNumMipLevels=1, mWidth=4, mHeight=4, mDepth=1, mArraySize=1, mSurfaceFormat=DXT1 */
        dxt1_pkt[o++] = 1u; o += 3u;
        dxt1_pkt[o++] = 4u; o += 3u;
        dxt1_pkt[o++] = 4u; o += 3u;
        dxt1_pkt[o++] = 1u; o += 3u;
        dxt1_pkt[o++] = 1u; o += 3u;
        dxt1_pkt[o++] = (uint8_t)TWD_T3_FMT_DXT1; o += 3u;
        /* layout=1, gamma=2, msaa=0, usage=0, type=1 */
        dxt1_pkt[o++] = 1u; o += 3u;
        dxt1_pkt[o++] = 2u; o += 3u;
        o += 4u;
        o += 4u;
        dxt1_pkt[o++] = 1u; o += 3u;
        /* mSwizzle (block_size=8, {0,1,2,3}) */
        dxt1_pkt[o++] = 8u; o += 3u;
        dxt1_pkt[o++] = 0u; dxt1_pkt[o++] = 1u; dxt1_pkt[o++] = 2u; dxt1_pkt[o++] = 3u;
        /* 3 floats + 2 int32 + 4 floats = 36 bytes */
        o += 36u;
        /* mArrayFrameNames (block_size=8, count=0), mToonRegions (block_size=8, count=0) */
        dxt1_pkt[o++] = 8u; o += 3u; o += 4u;
        dxt1_pkt[o++] = 8u; o += 3u; o += 4u;
        /* StreamHeader: regions=1, aux=0, total=8 */
        dxt1_pkt[o++] = 1u; o += 3u;
        o += 4u;
        dxt1_pkt[o++] = 8u; o += 3u;
        /* RegionStreamHeader: face=0, mip=0, mip_cnt=1, data_size=8, pitch=8, slice=8 */
        o += 4u;
        o += 4u;
        dxt1_pkt[o++] = 1u; o += 3u;
        dxt1_pkt[o++] = 8u; o += 3u;
        dxt1_pkt[o++] = 8u; o += 3u;
        dxt1_pkt[o++] = 8u; o += 3u;
        {
            uint32_t def_sz = (uint32_t)(o - def_start);
            memcpy(dxt1_pkt + def_off, &def_sz, 4u);
            uint32_t tex_asz = 8u;
            memcpy(dxt1_pkt + async_off, &tex_asz, 4u);
        }
        /* DXT1 block: c0=0xF800 (red), c1=0x001F (blue), indices [0,1,2,3,...] */
        dxt1_pkt[o++] = 0x00u; dxt1_pkt[o++] = 0xF8u;
        dxt1_pkt[o++] = 0x1Fu; dxt1_pkt[o++] = 0x00u;
        dxt1_pkt[o++] = 0xE4u; /* 11 10 01 00 => idx 0,1,2,3 */
        dxt1_pkt[o++] = 0x00u; dxt1_pkt[o++] = 0x00u; dxt1_pkt[o++] = 0x00u;

        twd_d3dtx_image_t img;
        TWD_CHECK(twd_d3dtx_parse_memory(dxt1_pkt, o, &img) == 0);
        TWD_CHECK(img.width == 4u && img.height == 4u);
        TWD_CHECK(strcmp(img.name, "ui_splash") == 0);
        TWD_CHECK(img.surface_format == TWD_T3_FMT_DXT1);
        TWD_CHECK(img.mip0_size == 8u);

        uint8_t *dec_rgba = NULL;
        size_t dec_sz = 0u;
        TWD_CHECK(twd_d3dtx_decode_rgba8(&img, &dec_rgba, &dec_sz) == 0);
        TWD_CHECK(dec_rgba != NULL && dec_sz == 64u);
        TWD_CHECK(dec_rgba[0] == 255u && dec_rgba[1] == 0u && dec_rgba[2] == 0u && dec_rgba[3] == 255u);
        TWD_CHECK(dec_rgba[4] == 0u && dec_rgba[5] == 0u && dec_rgba[6] == 255u && dec_rgba[7] == 255u);
        TWD_CHECK(dec_rgba[8] == 170u && dec_rgba[9] == 0u && dec_rgba[10] == 85u && dec_rgba[11] == 255u);
        TWD_CHECK(dec_rgba[12] == 85u && dec_rgba[13] == 0u && dec_rgba[14] == 170u && dec_rgba[15] == 255u);
        free(dec_rgba);
        twd_d3dtx_free(&img);

        twd_gfx_texture_t *up_tex = twd_d3dtx_upload_gfx_texture(gfx_dev, dxt1_pkt, o, &img);
        TWD_CHECK(up_tex != NULL);
        size_t up_sz = 0u;
        const uint8_t *up_px = (const uint8_t *)twd_gfx_texture_data(up_tex, &up_sz);
        TWD_CHECK(up_px != NULL && up_sz == 64u);
        TWD_CHECK(up_px[0] == 255u && up_px[6] == 255u && up_px[12] == 85u);
        TWD_CHECK(twd_gfx_texture_get_alpha_class(up_tex) == TWD_BLEND_OPAQUE);
        twd_gfx_texture_destroy(up_tex);
        twd_d3dtx_free(&img);

        /* Also verify DXT5 alpha interpolation + ARGB8 swizzle */
        uint8_t dxt5_blk[16] = {
            240u, 20u, 0x09u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, /* alpha idx 0=1, idx 1=1 -> a0=240, a1=20 */
            0xE0u, 0x07u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u  /* green */
        };
        twd_d3dtx_image_t synthetic;
        memset(&synthetic, 0, sizeof(synthetic));
        synthetic.width = 4u;
        synthetic.height = 4u;
        synthetic.surface_format = TWD_T3_FMT_DXT5;
        synthetic.mip0_size = sizeof(dxt5_blk);
        synthetic.mip0_data = dxt5_blk;
        TWD_CHECK(twd_d3dtx_decode_rgba8(&synthetic, &dec_rgba, &dec_sz) == 0);
        TWD_CHECK(dec_rgba[1] == 255u && dec_rgba[3] == 20u); /* pixel 0: green=255, alpha idx=1 -> a1=20 */
        TWD_CHECK(dec_rgba[7] == 20u);                      /* pixel 1: alpha idx=1 -> 20 */
        TWD_CHECK(dec_rgba[11] == 240u);                    /* pixel 2: alpha idx=0 -> 240 */
        free(dec_rgba);

        uint8_t argb_px[8] = {10u, 20u, 30u, 200u, 40u, 50u, 60u, 100u};
        synthetic.width = 2u;
        synthetic.height = 1u;
        synthetic.surface_format = TWD_T3_FMT_ARGB8;
        synthetic.mip0_pitch = 8u;
        synthetic.mip0_size = sizeof(argb_px);
        synthetic.mip0_data = argb_px;
        TWD_CHECK(twd_d3dtx_decode_rgba8(&synthetic, &dec_rgba, &dec_sz) == 0);
        TWD_CHECK(dec_sz == 8u);
        TWD_CHECK(dec_rgba[0] == 30u && dec_rgba[1] == 20u && dec_rgba[2] == 10u && dec_rgba[3] == 200u);
        TWD_CHECK(dec_rgba[4] == 60u && dec_rgba[5] == 50u && dec_rgba[6] == 40u && dec_rgba[7] == 100u);
        free(dec_rgba);
    }

    {
        /* Test D3D11 SRV binding, software backbuffer sprite blit, and Telltale .font parser/blitter */
        twd_gfx_device_t *bb_dev = twd_d3d11_get_gfx_device(rd3d);
        TWD_CHECK(bb_dev != NULL);

        float clr[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        twd_gfx_clear(bb_dev, clr, 1.0f, 0u);
        uint32_t bb_w = 0u, bb_h = 0u;
        size_t bb_sz = 0u;
        const uint8_t *bb_px = twd_gfx_backbuffer_data(bb_dev, &bb_w, &bb_h, &bb_sz);
        TWD_CHECK(bb_px != NULL && bb_w > 0u && bb_h > 0u && bb_sz == (size_t)bb_w * (size_t)bb_h * 4u);
        TWD_CHECK(bb_px[0] == 0u && bb_px[3] == 255u);

        twd_d3d11_tex2d_desc_t t2d;
        memset(&t2d, 0, sizeof(t2d));
        t2d.width = 4u;
        t2d.height = 4u;
        t2d.mip_levels = 1u;
        t2d.array_size = 1u;
        t2d.format = 28u;
        uint8_t page_rgba[4 * 4 * 4];
        memset(page_rgba, 0, sizeof(page_rgba));
        /* Fill top-left 2x2 texels with red=255 in channel 0 (R) and alpha=255 */
        for (int py = 0; py < 2; ++py) {
            for (int px = 0; px < 2; ++px) {
                size_t idx = ((size_t)py * 4u + (size_t)px) * 4u;
                page_rgba[idx + 0u] = 255u;
                page_rgba[idx + 1u] = 128u;
                page_rgba[idx + 2u] = 64u;
                page_rgba[idx + 3u] = 255u;
            }
        }
        twd_d3d11_subresource_data_t init_sub;
        init_sub.sys_mem = page_rgba;
        init_sub.sys_mem_pitch = 16u;
        init_sub.sys_mem_slice_pitch = 64u;
        void *d3d_tex = NULL;
        typedef int32_t (*create_t2d_fn)(void *, const twd_d3d11_tex2d_desc_t *, const twd_d3d11_subresource_data_t *, void **);
        typedef int32_t (*create_srv_fn)(void *, void *, const void *, void **);
        typedef void (*ps_srv_fn)(void *, uint32_t, uint32_t, void *const *);
        TWD_CHECK(((create_t2d_fn)(*(void *const **)rd3d)[5])(rd3d, &t2d, &init_sub, &d3d_tex) == 0);
        TWD_CHECK(d3d_tex != NULL);
        void *d3d_srv = NULL;
        TWD_CHECK(((create_srv_fn)(*(void *const **)rd3d)[7])(rd3d, d3d_tex, NULL, &d3d_srv) == 0);
        TWD_CHECK(d3d_srv != NULL);
        void *bb_ctx = NULL;
        ((void (*)(void *, void **))(*(void *const **)rd3d)[40])(rd3d, &bb_ctx);
        TWD_CHECK(bb_ctx != NULL);
        ((ps_srv_fn)(*(void *const **)bb_ctx)[8])(bb_ctx, 0u, 1u, &d3d_srv);
        TWD_CHECK(((uint32_t (*)(void *))(*(void *const **)d3d_srv)[2])(d3d_srv) == 0u);
        TWD_CHECK(((uint32_t (*)(void *))(*(void *const **)d3d_tex)[2])(d3d_tex) == 0u);
        TWD_CHECK(((uint32_t (*)(void *))(*(void *const **)bb_ctx)[2])(bb_ctx) >= 1u);

        /* Build synthetic MSV6 Font with 1 glyph ('A' = 65) mapped to top-left 2x2 on 4x4 channel 0 */
        uint8_t fpkt[256];
        memset(fpkt, 0, sizeof(fpkt));
        size_t fo = 0u;
        memcpy(fpkt + fo, "6VSM", 4u); fo += 4u;
        size_t f_def_off = fo; fo += 4u;
        fo += 8u; /* debug + async */
        fo += 4u; /* type_count = 0 */
        size_t f_start = fo;
        /* mName ("ui", len=2, block=10) */
        fpkt[fo++] = 10u; fo += 3u;
        fpkt[fo++] = 2u; fo += 3u;
        fpkt[fo++] = 'u'; fpkt[fo++] = 'i';
        /* mbUnicode (1), mHeight (16.0f), mBase (12.0f) */
        fpkt[fo++] = 1u;
        { float fh = 16.0f, fb = 12.0f; memcpy(fpkt + fo, &fh, 4u); fo += 4u; memcpy(fpkt + fo, &fb, 4u); fo += 4u; }
        /* mGlyphInfo (Map<uint32, GlyphInfo>): 1 entry (4 + 44 = 48B) -> block=4+4+48=56 */
        fpkt[fo++] = 56u; fo += 3u;
        fpkt[fo++] = 1u; fo += 3u; /* count = 1 */
        fpkt[fo++] = 'A'; fo += 3u; /* key = 65 */
        /* texture_page=0 (4B), channel=0 (4B), u0=0.0, u1=0.5, v0=0.0, v1=0.5, w=2, h=2, xoff=0, yoff=0, xadv=4 */
        fo += 8u;
        {
            float gf[9] = {0.0f, 0.5f, 0.0f, 0.5f, 2.0f, 2.0f, 0.0f, 0.0f, 4.0f};
            memcpy(fpkt + fo, gf, sizeof(gf));
            fo += sizeof(gf);
        }
        /* mTexturePages (DCArray): block=16, count=1, hash */
        fpkt[fo++] = 16u; fo += 3u;
        fpkt[fo++] = 1u; fo += 3u;
        fo += 8u;
        /* mIsDistanceField, mIsRuntime, mIsFiltered */
        fpkt[fo++] = 0u; fpkt[fo++] = 0u; fpkt[fo++] = 1u;
        /* mTtfData (block=8, size=0), mBasePointSize (16.0f), mPreferredPointSizes (block=8, count=0) */
        fpkt[fo++] = 8u; fo += 3u; fo += 4u;
        { float bps = 16.0f; memcpy(fpkt + fo, &bps, 4u); fo += 4u; }
        fpkt[fo++] = 8u; fo += 3u; fo += 4u;
        {
            uint32_t f_dsz = (uint32_t)(fo - f_start);
            memcpy(fpkt + f_def_off, &f_dsz, 4u);
        }

        twd_font_t tfnt;
        TWD_CHECK(twd_font_parse_memory(fpkt, fo, &tfnt) == 0);
        TWD_CHECK(strcmp(tfnt.name, "ui") == 0 && tfnt.glyph_count == 1u);
        const twd_font_glyph_t *ag = twd_font_find_glyph(&tfnt, (uint32_t)'A');
        TWD_CHECK(ag != NULL && ag->channel == 0 && ag->x_advance == 4.0f);

        twd_gfx_texture_t *page_tex = twd_gfx_texture_create(bb_dev, 4u, 4u, 28u);
        TWD_CHECK(page_tex != NULL);
        TWD_CHECK(twd_gfx_texture_update(page_tex, page_rgba, sizeof(page_rgba)) == 0);
        TWD_CHECK(twd_font_attach_page(&tfnt, 0u, page_tex) == 0);

        static const uint8_t cyan[4] = {10u, 200u, 250u, 255u};
        float adv = twd_font_draw_text(bb_dev, &tfnt, 4.0f, 4.0f, 1.0f, cyan, "A");
        TWD_CHECK(adv == 4.0f);
        size_t px_off = ((size_t)4u * (size_t)bb_w + 4u) * 4u;
        TWD_CHECK(bb_px[px_off + 0u] == 10u && bb_px[px_off + 1u] == 200u && bb_px[px_off + 2u] == 250u);
        twd_gfx_texture_destroy(page_tex);
        twd_font_free(&tfnt);
    }

    {
        /* Test Telltale Scene (.scene) MSV6 parser & active Scene/Agent registry */
        uint8_t sc_pkt[512];
        memset(sc_pkt, 0, sizeof(sc_pkt));
        size_t so = 0u;
        memcpy(sc_pkt + so, "6VSM", 4u); so += 4u;
        size_t sc_def_off = so; so += 4u;
        so += 8u; /* debug + async */
        so += 4u; /* type_count = 0 */
        size_t sc_start = so;
        /* mbHidden = 0 */
        sc_pkt[so++] = 0u;
        /* mName ("Menu.scene", len=10, block=4+4+10=18) */
        sc_pkt[so++] = 18u; so += 3u;
        sc_pkt[so++] = 10u; so += 3u;
        memcpy(sc_pkt + so, "Menu.scene", 10u); so += 10u;
        /* mReferencedScenes (block=16, count=1, 8-byte hash) */
        sc_pkt[so++] = 16u; so += 3u;
        sc_pkt[so++] = 1u; so += 3u;
        {
            uint64_t refh = twd_crc64(0ULL, "Backdrop.scene");
            memcpy(sc_pkt + so, &refh, 8u);
            so += 8u;
        }
        /* mAgentList: blocked AgentList */
        size_t al_blk_off = so; so += 4u;
        sc_pkt[so++] = 2u; so += 3u; /* agent_count = 2 */

        /* Agent 0: "MenuCamera" with Vec3 "Agent Position" = {1.0f, 2.5f, -4.0f} */
        sc_pkt[so++] = 18u; so += 3u; /* name block: 4 + 4 + 10 */
        sc_pkt[so++] = 10u; so += 3u;
        memcpy(sc_pkt + so, "MenuCamera", 10u); so += 10u;
        {
            uint32_t pv = 2u, pf = 0u;
            memcpy(sc_pkt + so, &pv, 4u); so += 4u;
            memcpy(sc_pkt + so, &pf, 4u); so += 4u;
            size_t pb_off = so; so += 4u;
            size_t pb_st = so;
            so += 4u; /* parent_cnt = 0 */
            sc_pkt[so++] = 1u; so += 3u; /* num_groups = 1 */
            uint64_t tc = twd_crc64(0ULL, "Vector3");
            memcpy(sc_pkt + so, &tc, 8u); so += 8u;
            sc_pkt[so++] = 1u; so += 3u; /* count = 1 */
            uint64_t kc = twd_crc64(0ULL, "Agent Position");
            memcpy(sc_pkt + so, &kc, 8u); so += 8u;
            float v3[3] = {1.0f, 2.5f, -4.0f};
            memcpy(sc_pkt + so, v3, sizeof(v3)); so += sizeof(v3);
            uint32_t pb_sz = (uint32_t)(so - pb_st);
            memcpy(sc_pkt + pb_off, &pb_sz, 4u);
        }

        /* Agent 1: "UI_Title" with bool "Visible" = 0, String "UI Text" = "PLAY" */
        sc_pkt[so++] = 16u; so += 3u; /* name block: 4 + 4 + 8 */
        sc_pkt[so++] = 8u; so += 3u;
        memcpy(sc_pkt + so, "UI_Title", 8u); so += 8u;
        {
            uint32_t pv = 2u, pf = 0u;
            memcpy(sc_pkt + so, &pv, 4u); so += 4u;
            memcpy(sc_pkt + so, &pf, 4u); so += 4u;
            size_t pb_off = so; so += 4u;
            size_t pb_st = so;
            so += 4u; /* parent_cnt = 0 */
            sc_pkt[so++] = 2u; so += 3u; /* num_groups = 2 */
            uint64_t tc_b = twd_crc64(0ULL, "bool");
            memcpy(sc_pkt + so, &tc_b, 8u); so += 8u;
            sc_pkt[so++] = 1u; so += 3u;
            uint64_t kc_v = twd_crc64(0ULL, "Visible");
            memcpy(sc_pkt + so, &kc_v, 8u); so += 8u;
            sc_pkt[so++] = 0u;
            uint64_t tc_s = twd_crc64(0ULL, "String");
            memcpy(sc_pkt + so, &tc_s, 8u); so += 8u;
            sc_pkt[so++] = 1u; so += 3u;
            uint64_t kc_t = twd_crc64(0ULL, "UI Text");
            memcpy(sc_pkt + so, &kc_t, 8u); so += 8u;
            sc_pkt[so++] = 4u; so += 3u;
            memcpy(sc_pkt + so, "PLAY", 4u); so += 4u;
            uint32_t pb_sz = (uint32_t)(so - pb_st);
            memcpy(sc_pkt + pb_off, &pb_sz, 4u);
        }

        {
            uint32_t al_blk_sz = (uint32_t)(so - al_blk_off);
            memcpy(sc_pkt + al_blk_off, &al_blk_sz, 4u);
            uint32_t sc_def_sz = (uint32_t)(so - sc_start);
            memcpy(sc_pkt + sc_def_off, &sc_def_sz, 4u);
        }

        twd_scene_t sc_parsed;
        TWD_CHECK(twd_scene_parse_memory(sc_pkt, so, &sc_parsed) == 0);
        TWD_CHECK(strcmp(sc_parsed.name, "Menu.scene") == 0);
        TWD_CHECK(sc_parsed.hidden == 0 && sc_parsed.ref_scene_count == 1u);
        TWD_CHECK(sc_parsed.agent_count == 2u);
        twd_scene_agent_t *cam = twd_scene_find_agent(&sc_parsed, "menucamera");
        TWD_CHECK(cam != NULL && cam->visible == 1 &&
                  cam->pos[0] == 1.0f && cam->pos[1] == 2.5f && cam->pos[2] == -4.0f);
        twd_scene_agent_t *title = twd_scene_find_agent(&sc_parsed, "UI_Title");
        TWD_CHECK(title != NULL && title->visible == 0 && strcmp(title->ui_text, "PLAY") == 0);
        twd_scene_free(&sc_parsed);

        twd_scene_mgr_t *smgr = twd_scene_mgr_create();
        TWD_CHECK(smgr != NULL);
        TWD_CHECK(twd_scene_mgr_open(smgr, "Menu.scene") == 0);
        float apos[3] = {3.0f, 4.0f, 5.0f};
        TWD_CHECK(twd_scene_mgr_add_agent(smgr, "Menu.scene", "Cursor", apos) == 0);
        TWD_CHECK(twd_scene_mgr_add(smgr, "Overlay.scene") == 0);
        TWD_CHECK(twd_scene_mgr_scene_count(smgr) == 2u);
        TWD_CHECK(twd_scene_mgr_total_agent_count(smgr) == 1u);
        TWD_CHECK(twd_scene_mgr_hide(smgr, "Overlay.scene", 1) == 0);
        TWD_CHECK(twd_scene_mgr_find(smgr, "Overlay.scene")->hidden == 1);
        TWD_CHECK(twd_scene_mgr_find_agent(smgr, "Cursor", NULL)->pos[1] == 4.0f);
        TWD_CHECK(twd_scene_mgr_remove(smgr, "Overlay.scene") == 0);
        TWD_CHECK(twd_scene_mgr_scene_count(smgr) == 1u);
        twd_scene_mgr_destroy(smgr);
    }

    {
        /* Test twd_gfx_draw_line & Telltale D3DMesh (.d3dmesh / T3GFXBuffer) parse, GPU upload & wireframe raster */
        twd_gfx_device_t *mdev = twd_gfx_device_create(&(twd_gfx_desc_t){NULL, 48u, 48u, -1, 0});
        TWD_CHECK(mdev != NULL);
        static const float clr_bg[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        twd_gfx_clear(mdev, clr_bg, 1.0f, 0u);
        static const uint8_t lime[4] = {40u, 240u, 60u, 255u};
        TWD_CHECK(twd_gfx_draw_line(mdev, 2, 2, 6, 2, lime) == 0);
        size_t mb_bytes = 0u;
        const uint8_t *mb_px = (const uint8_t *)twd_gfx_backbuffer_data(mdev, NULL, NULL, &mb_bytes);
        TWD_CHECK(mb_px != NULL && mb_bytes == 48u * 48u * 4u);
        size_t l_off = ((size_t)2u * 48u + 4u) * 4u;
        TWD_CHECK(mb_px[l_off + 0u] == 40u && mb_px[l_off + 1u] == 240u && mb_px[l_off + 2u] == 60u);

        uint8_t dm_pkt[512];
        memset(dm_pkt, 0, sizeof(dm_pkt));
        size_t mo = 0u;
        memcpy(dm_pkt + mo, "6VSM", 4u); mo += 4u;
        size_t dm_def_off = mo; mo += 4u;
        mo += 8u; /* debug + async */
        mo += 4u; /* type_count = 0 */
        size_t dm_start = mo;
        /* mName ("tri") */
        dm_pkt[mo++] = 11u; mo += 3u;
        dm_pkt[mo++] = 3u; mo += 3u;
        memcpy(dm_pkt + mo, "tri", 3u); mo += 3u;
        /* mVersion = 55, mbHasProps = 0, lightmapScale = 1.0f, uv_ver = 0, lod_param_crc */
        dm_pkt[mo++] = 55u; mo += 3u;
        dm_pkt[mo++] = 0u;
        { float lms = 1.0f; memcpy(dm_pkt + mo, &lms, 4u); mo += 4u; }
        mo += 4u;
        { uint64_t lcrc = 0x1122334455667788ULL; memcpy(dm_pkt + mo, &lcrc, 8u); mo += 8u; }
        mo += 4u; /* dep_cnt = 0 */
        dm_pkt[mo++] = 0u; /* has_cp = 0 */
        /* mMeshData block */
        size_t md_blk_off = mo; mo += 4u;
        size_t md_start = mo;
        /* mLODs block */
        size_t lods_blk_off = mo; mo += 4u;
        size_t lods_start = mo;
        dm_pkt[mo++] = 1u; mo += 3u; /* lod_cnt = 1 */
        /* mBatches[0]: 1 batch * 24B + 4B count + 4B blk = 32B */
        dm_pkt[mo++] = 32u; mo += 3u;
        dm_pkt[mo++] = 1u; mo += 3u;
        mo += 8u; /* base=0, start=0 */
        dm_pkt[mo++] = 1u; mo += 3u; /* num_primitives = 1 */
        dm_pkt[mo++] = 3u; mo += 3u; /* num_indices = 3 */
        mo += 8u; /* material_index=0, pad=0 */
        /* mBatches[1]: empty */
        dm_pkt[mo++] = 8u; mo += 3u; mo += 4u;
        /* LOD0 fields: mask(4) + bbox(24) + bsphere(16) + endian(4) + posScale(12) + posWScale(12) + posOffset(12) + area/key(8) + vertCount(4) + flags(4) */
        dm_pkt[mo++] = 1u; mo += 3u;
        mo += 24u + 16u + 4u;
        { float one = 1.0f; memcpy(dm_pkt + mo, &one, 4u); memcpy(dm_pkt + mo + 4u, &one, 4u); memcpy(dm_pkt + mo + 8u, &one, 4u); }
        mo += 12u + 12u + 12u + 8u;
        dm_pkt[mo++] = 3u; mo += 3u; /* vertex_count = 3 */
        mo += 4u; /* flags */
        { uint32_t lsz = (uint32_t)(mo - lods_start) + 4u; memcpy(dm_pkt + lods_blk_off, &lsz, 4u); }
        /* 6 blocks: mTextures (1 entry "tri.d3dtx"), mMaterials (1 entry "Mat_UI"), + 4 empty */
        /* mTextures block: 4 (outer blk) + 4 (cnt=1) + 4 (inner blk=17) + 4 (len=9) + 9 ("tri.d3dtx") = 25 */
        dm_pkt[mo++] = 25u; mo += 3u;
        dm_pkt[mo++] = 1u; mo += 3u;
        dm_pkt[mo++] = 17u; mo += 3u;
        dm_pkt[mo++] = 9u; mo += 3u;
        memcpy(dm_pkt + mo, "tri.d3dtx", 9u); mo += 9u;
        /* mMaterials block: 4 (outer blk) + 4 (cnt=1) + 4 (inner blk=14) + 4 (len=6) + 6 ("Mat_UI") = 22 */
        dm_pkt[mo++] = 22u; mo += 3u;
        dm_pkt[mo++] = 1u; mo += 3u;
        dm_pkt[mo++] = 14u; mo += 3u;
        dm_pkt[mo++] = 6u; mo += 3u;
        memcpy(dm_pkt + mo, "Mat_UI", 6u); mo += 6u;
        for (uint32_t dci = 0u; dci < 4u; ++dci) {
            dm_pkt[mo++] = 8u; mo += 3u; mo += 4u;
        }
        mo += 4u; /* mVertexStreams = 0 */
        mo += 4u; /* uv_cnt = 0 */
        dm_pkt[mo++] = 1u; mo += 3u; /* vs_cnt = 1 */
        mo += 32u; /* VertexState 32B header */
        /* Index T3GFXBuffer: num=3, stride=2, {0,1,2} */
        dm_pkt[mo++] = 3u; mo += 3u;
        dm_pkt[mo++] = 2u; mo += 3u;
        {
            uint16_t idxs[3] = {0u, 1u, 2u};
            memcpy(dm_pkt + mo, idxs, sizeof(idxs));
            mo += sizeof(idxs);
        }
        /* Vertex T3GFXBuffer: num=3, stride=20, {(vx,vy,vz, u,v)} */
        dm_pkt[mo++] = 3u; mo += 3u;
        dm_pkt[mo++] = 20u; mo += 3u;
        {
            float vtx[15] = {
                0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                1.0f, 0.0f, 0.0f, 1.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f, 1.0f
            };
            memcpy(dm_pkt + mo, vtx, sizeof(vtx));
            mo += sizeof(vtx);
        }
        {
            uint32_t msz = (uint32_t)(mo - md_start) + 4u;
            memcpy(dm_pkt + md_blk_off, &msz, 4u);
            uint32_t dsz = (uint32_t)(mo - dm_start);
            memcpy(dm_pkt + dm_def_off, &dsz, 4u);
        }

        twd_d3dmesh_t dmesh;
        TWD_CHECK(twd_d3dmesh_parse_memory(dm_pkt, mo, &dmesh) == 0);
        TWD_CHECK(strcmp(dmesh.name, "tri") == 0);
        TWD_CHECK(dmesh.version == 55 && dmesh.lod_count == 1u);
        TWD_CHECK(dmesh.batch_count == 1u && dmesh.batches[0].num_indices == 3u);
        TWD_CHECK(dmesh.texture_count == 1u && strcmp(dmesh.textures[0], "tri.d3dtx") == 0);
        TWD_CHECK(dmesh.material_count == 1u && strcmp(dmesh.materials[0], "Mat_UI") == 0);
        TWD_CHECK(dmesh.vertex_count == 3u && dmesh.vertex_stride == 20u);
        TWD_CHECK(dmesh.index_count == 3u && dmesh.index_stride == 2u);

        twd_d3dmesh_gpu_t dgpu;
        TWD_CHECK(twd_d3dmesh_upload_gfx(mdev, &dmesh, &dgpu) == 0);
        TWD_CHECK(dgpu.vb != NULL && dgpu.ib != NULL && dgpu.index_count == 3u);

        static const uint8_t magenta[4] = {250u, 30u, 220u, 255u};
        TWD_CHECK(twd_d3dmesh_draw_wire(mdev, &dmesh, 24.0f, 24.0f, 24.0f, magenta) == 0);
        size_t mp_off = ((size_t)24u * 48u + 24u) * 4u;
        TWD_CHECK(mb_px[mp_off + 0u] == 250u && mb_px[mp_off + 1u] == 30u && mb_px[mp_off + 2u] == 220u);

        /* Direct textured twd_gfx_draw_triangle + shaded/textured twd_d3dmesh_draw_shaded */
        static const uint8_t yellow_2x2[16] = {
            240u, 200u, 40u, 255u, 240u, 200u, 40u, 255u,
            240u, 200u, 40u, 255u, 240u, 200u, 40u, 255u
        };
        twd_gfx_texture_t *tri_tex = twd_gfx_texture_create(mdev, 2u, 2u, 28u);
        TWD_CHECK(tri_tex != NULL);
        TWD_CHECK(twd_gfx_texture_update(tri_tex, yellow_2x2, sizeof(yellow_2x2)) == 0);

        twd_gfx_clear(mdev, clr_bg, 1.0f, 0u);
        twd_gfx_vertex2d_t tv[3] = {
            { 6.0f,  6.0f, 0.0f, 0.0f, 0.0f, {255u, 255u, 255u, 255u}},
            {16.0f,  6.0f, 0.0f, 1.0f, 0.0f, {255u, 255u, 255u, 255u}},
            { 6.0f, 16.0f, 0.0f, 0.0f, 1.0f, {255u, 255u, 255u, 255u}}
        };
        TWD_CHECK(twd_gfx_draw_triangle(mdev, tri_tex, tv) == 0);
        size_t tp_off = ((size_t)8u * 48u + 8u) * 4u;
        TWD_CHECK(mb_px[tp_off + 0u] == 240u && mb_px[tp_off + 1u] == 200u && mb_px[tp_off + 2u] == 40u);

        twd_gfx_clear(mdev, clr_bg, 1.0f, 0u);
        static const uint8_t full_white[4] = {255u, 255u, 255u, 255u};
        TWD_CHECK(twd_d3dmesh_draw_shaded(mdev, &dmesh, tri_tex, 24.0f, 24.0f, 24.0f, full_white) == 0);
        size_t sp_off = ((size_t)22u * 48u + 26u) * 4u;
        TWD_CHECK(mb_px[sp_off + 0u] > 100u && mb_px[sp_off + 1u] > 80u && mb_px[sp_off + 2u] > 10u);

        twd_gfx_texture_destroy(tri_tex);
        twd_d3dmesh_gpu_free(&dgpu);
        twd_d3dmesh_free(&dmesh);
        twd_gfx_device_destroy(mdev);
    }

    {
        /* Test SaveLoad Manager persistence, MSV6 PropertySet round-trip, & corruption detection */
        twd_save_mgr_t *svm = twd_save_mgr_create("twd_rt_save_test_dir");
        TWD_CHECK(svm != NULL);
        char sdir[256];
        TWD_CHECK(twd_save_mgr_get_dir(svm, sdir, sizeof(sdir)) > 0);
        TWD_CHECK(twd_path_is_dir("twd_rt_save_test_dir") == 1);

        TWD_CHECK(twd_save_set_display_name(svm, "Ep1_BoardingSchool") == 0);
        TWD_CHECK(twd_save_set_active_scene(svm, "Menu.scene") == 0);
        TWD_CHECK(twd_save_set_prop_bool(svm, "saved_friend", 1) == 0);
        TWD_CHECK(twd_save_set_prop_i32(svm, "aj_attitude", 42) == 0);
        TWD_CHECK(twd_save_set_prop_f32(svm, "gamma_val", 1.25f) == 0);
        TWD_CHECK(twd_save_set_prop_str(svm, "partner_choice", "Violet") == 0);

        TWD_CHECK(twd_save_game(svm, NULL) == 0);
        TWD_CHECK(twd_save_exists(svm, "default.save") == 1);
        TWD_CHECK(twd_save_is_corrupt(svm, NULL) == 0);

        TWD_CHECK(twd_save_new_game(svm, 2u) == 0);
        TWD_CHECK(twd_save_get_prop_i32(svm, "aj_attitude", -1) == -1);
        TWD_CHECK(twd_load_game(svm, "default") == 0);
        TWD_CHECK(twd_save_get_prop_bool(svm, "saved_friend", 0) == 1);
        TWD_CHECK(twd_save_get_prop_i32(svm, "aj_attitude", -1) == 42);
        TWD_CHECK(twd_save_get_prop_f32(svm, "gamma_val", 0.0f) == 1.25f);
        TWD_CHECK(strcmp(twd_save_get_prop_str(svm, "partner_choice", ""), "Violet") == 0);

        char sv_slot[64], sv_disp[64], sv_sc[64];
        int32_t sv_seq = 0;
        twd_save_get_metadata(svm, sv_slot, sizeof(sv_slot), sv_disp, sizeof(sv_disp),
                              sv_sc, sizeof(sv_sc), &sv_seq);
        TWD_CHECK(strcmp(sv_slot, "default.save") == 0);
        TWD_CHECK(strcmp(sv_disp, "Ep1_BoardingSchool") == 0);
        TWD_CHECK(strcmp(sv_sc, "Menu.scene") == 0);
        TWD_CHECK(sv_seq == 1);

        /* Corrupt save slot detection */
        twd_file_t cf;
        TWD_CHECK(twd_file_open("twd_rt_save_test_dir/bad.save",
                                TWD_FILE_OPEN_WRITE | TWD_FILE_CREATE, &cf) == 0);
        TWD_CHECK(twd_file_write(&cf, "BADD0000", 8u) == 8);
        TWD_CHECK(twd_file_close(&cf) == 0);
        TWD_CHECK(twd_save_is_corrupt(svm, "bad.save") == 1);
        TWD_CHECK(twd_load_game(svm, "bad.save") != 0);

        TWD_CHECK(twd_save_delete(svm, "bad.save") == 0);
        TWD_CHECK(twd_save_delete(svm, NULL) == 0);
        TWD_CHECK(twd_save_exists(svm, "default.save") == 0);
        TWD_CHECK(twd_save_reset_game(svm) == 0);
        twd_save_mgr_destroy(svm);
        (void)twd_rmdir("twd_rt_save_test_dir");
    }

    {
        /* Telltale Blowfish v7, RFC 1951 raw DEFLATE, ECTT encrypted mount, & LEo/LEn Lua */
        static const char k_test_key[] = "TWD-UNIT-TEST-KEY-2026";
        twd_blowfish_t bf;
        TWD_CHECK(twd_blowfish_init(&bf, NULL, 0u) != 0);
        TWD_CHECK(twd_blowfish_init(&bf, k_test_key, strlen(k_test_key)) == 0);

        uint8_t plain16[16] = {
            0x01u, 0x23u, 0x45u, 0x67u, 0x89u, 0xABu, 0xCDu, 0xEFu,
            'T', 'W', 'D', '_', 'V', '7', '_', '!'
        };
        uint8_t work16[16];
        memcpy(work16, plain16, sizeof(work16));
        TWD_CHECK(twd_blowfish_encrypt_v7(&bf, work16, sizeof(work16)) == 0);
        TWD_CHECK(memcmp(work16, plain16, sizeof(work16)) != 0);
        TWD_CHECK(twd_blowfish_decrypt_v7(&bf, work16, sizeof(work16)) == 0);
        TWD_CHECK(memcmp(work16, plain16, sizeof(work16)) == 0);

        /* twd_inflate_raw: fixed/compressed RFC 1951 stream */
        static const uint8_t k_deflate_comp[21] = {
            0x0bu, 0x09u, 0x77u, 0x89u, 0x77u, 0x71u, 0x75u, 0xf3u,
            0x71u, 0x0cu, 0x71u, 0x8du, 0xf7u, 0xf7u, 0x8eu, 0x0fu,
            0xc1u, 0xc7u, 0x55u, 0x04u, 0x00u
        };
        uint8_t inf_out[64];
        size_t inf_written = 0u;
        memset(inf_out, 0, sizeof(inf_out));
        TWD_CHECK(twd_inflate_raw(k_deflate_comp, sizeof(k_deflate_comp),
                                  inf_out, sizeof(inf_out), &inf_written) == 0);
        TWD_CHECK(inf_written == 45u);
        TWD_CHECK(memcmp(inf_out, "TWD_DEFLATE_OK_TWD_DEFLATE_OK_TWD_DEFLATE_OK!", 45u) == 0);

        /* Encrypted ECTT archive (Blowfish v7 + raw DEFLATE stored block) with installed out-of-band key */
        TWD_CHECK(twd_crypto_install_archive_key(k_test_key, strlen(k_test_key)) == 0);
        static const char k_hello_txt[] = "ectt_ok";
        enum {
            EC_HDR = 12,
            EC_TOC = 28,
            EC_NAMES = 16,
            EC_DATA = 7,
            EC_RAW = EC_HDR + EC_TOC + EC_NAMES + EC_DATA
        };
        /* Wrap EC_RAW in an uncompressed DEFLATE stored block padded to an 8-byte Blowfish multiple */
        uint8_t ectt_chunk[5u + EC_RAW + 8u];
        memset(ectt_chunk, 0, sizeof(ectt_chunk));
        ectt_chunk[0] = 0x01u; /* BFINAL=1, BTYPE=00 (stored) */
        ttarch_wr_u16(ectt_chunk + 1u, (uint16_t)EC_RAW);
        ttarch_wr_u16(ectt_chunk + 3u, (uint16_t)(~(uint16_t)EC_RAW));
        uint8_t *ec_raw = ectt_chunk + 5u;
        memcpy(ec_raw + 0u, "4ATT", 4u);
        ttarch_wr_u32(ec_raw + 4u, EC_NAMES);
        ttarch_wr_u32(ec_raw + 8u, 1u);
        ttarch_wr_u64(ec_raw + 12u, twd_crc64(0ULL, "hello.txt"));
        ttarch_wr_u64(ec_raw + 20u, 0ULL);
        ttarch_wr_u32(ec_raw + 28u, EC_DATA);
        ttarch_wr_u16(ec_raw + 38u, 0u);
        memcpy(ec_raw + EC_HDR + EC_TOC, "hello.txt", 10u);
        memcpy(ec_raw + EC_HDR + EC_TOC + EC_NAMES, k_hello_txt, EC_DATA);
        size_t ec_chunk_len = ((5u + EC_RAW + 7u) / 8u) * 8u;
        TWD_CHECK(twd_blowfish_encrypt_v7(&bf, ectt_chunk, ec_chunk_len) == 0);

        uint8_t ectt_file[28u + sizeof(ectt_chunk)];
        memset(ectt_file, 0, sizeof(ectt_file));
        memcpy(ectt_file + 0u, "ECTT", 4u);
        ttarch_wr_u32(ectt_file + 4u, 0x10000u);
        ttarch_wr_u32(ectt_file + 8u, 1u);
        ttarch_wr_u64(ectt_file + 12u, 28ULL);
        ttarch_wr_u64(ectt_file + 20u, 28ULL + (uint64_t)ec_chunk_len);
        memcpy(ectt_file + 28u, ectt_chunk, ec_chunk_len);

        twd_file_t ef;
        TWD_CHECK(twd_file_open("twd_test_ectt.ttarch2",
                                TWD_FILE_OPEN_WRITE | TWD_FILE_CREATE, &ef) == 0);
        TWD_CHECK(twd_file_write(&ef, ectt_file, 28u + ec_chunk_len) == (int64_t)(28u + ec_chunk_len));
        TWD_CHECK(twd_file_close(&ef) == 0);

        twd_ttarch2_archive_t *ec_arc = twd_ttarch2_open("twd_test_ectt.ttarch2");
        TWD_CHECK(ec_arc != NULL);
        TWD_CHECK(twd_ttarch2_container_kind(ec_arc) == TWD_TTARCH2_ECTT);
        TWD_CHECK(twd_ttarch2_entry_count(ec_arc) == 1u);
        uint32_t ec_idx = 0u;
        TWD_CHECK(twd_ttarch2_find(ec_arc, "hello.txt", &ec_idx, NULL) == 0);
        size_t ec_sz = 0u;
        void *ec_buf = twd_ttarch2_read_entry_alloc(ec_arc, ec_idx, &ec_sz);
        TWD_CHECK(ec_buf != NULL && ec_sz == EC_DATA);
        TWD_CHECK(memcmp(ec_buf, k_hello_txt, EC_DATA) == 0);
        twd_ttarch2_free(ec_buf);
        twd_ttarch2_close(ec_arc);
        (void)twd_file_delete("twd_test_ectt.ttarch2");

        /* \x1bLEo encrypted Lua text & \x1bLEn encrypted Lua 5.2 bytecode */
        twd_lua_vm_t *ev_bf = twd_lua_vm_create();
        TWD_CHECK(ev_bf != NULL);
        uint8_t leo_pkt[4 + 16];
        memcpy(leo_pkt, "\x1bLEo", 4u);
        memcpy(leo_pkt + 4u, "k_leo = 77\n     ", 16u);
        TWD_CHECK(twd_blowfish_encrypt_v7(&bf, leo_pkt + 4u, 16u) == 0);
        TWD_CHECK(twd_lua_vm_exec_buffer(ev_bf, leo_pkt, sizeof(leo_pkt), "test.leo") == 0);
        TWD_CHECK(twd_lua_vm_last_chunk_kind(ev_bf) == TWD_LUA_CHUNK_LEO);
        const twd_lua_val_t *lv = twd_lua_vm_get_global(ev_bf, "k_leo");
        TWD_CHECK(lv != NULL && lv->kind == TWD_LUA_T_NUM && lv->u.num == 77.0f);

        static const uint8_t k_lua52_hdr_and_ret[] = {
            0x1Bu, 'L', 'u', 'a', 0x52u, 0x00u, 0x01u, 0x04u, 0x04u, 0x04u, 0x04u, 0x00u,
            0x19u, 0x93u, 0x0Du, 0x0Au, 0x1Au, 0x0Au,
            /* Proto: linedefined(4), lastlinedefined(4), numparams(1), is_vararg(1), maxstacksize(1) */
            0,0,0,0, 0,0,0,0, 0, 0, 2,
            /* code size=1: OP_RETURN (op=31, a=0, b=1 -> 0x0080001Fu) */
            1,0,0,0, 0x1Fu, 0x00u, 0x80u, 0x00u,
            /* constants=0, protos=0, upvals=0, source=0, lineinfo=0, locvars=0, upvalnames=0 */
            0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
        };
        uint8_t len_pkt[128];
        memset(len_pkt, 0, sizeof(len_pkt));
        memcpy(len_pkt, k_lua52_hdr_and_ret, sizeof(k_lua52_hdr_and_ret));
        len_pkt[2] = 'E'; len_pkt[3] = 'n';
        size_t len_total = 4u + (((sizeof(k_lua52_hdr_and_ret) - 4u) + 7u) & ~(size_t)7u);
        TWD_CHECK(twd_blowfish_encrypt_v7(&bf, len_pkt + 4u, len_total - 4u) == 0);
        TWD_CHECK(twd_lua_vm_exec_buffer(ev_bf, len_pkt, len_total, "test.len") == 0);
        TWD_CHECK(twd_lua_vm_last_chunk_kind(ev_bf) == TWD_LUA_CHUNK_LEN);
        twd_lua_vm_destroy(ev_bf);

        /* Synthetic retail-format compatibility: blocked D3DTX mPlatform, Scene 0x30 flag,
           PropertySet retail body_size + Handle<D3DMesh>, and async UNORM16 D3DMesh */
        uint8_t rdtx[224];
        memset(rdtx, 0, sizeof(rdtx));
        size_t rdo = 0u;
        memcpy(rdtx + rdo, "6VSM", 4u); rdo += 4u;
        size_t rd_def_off = rdo; rdo += 4u;
        rdo += 4u;
        size_t rd_async_off = rdo; rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 0u); rdo += 4u;
        size_t rd_start = rdo;
        ttarch_wr_u32(rdtx + rdo, 9u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 8u;   /* sampler */
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 4u;   /* blocked mPlatform size=8 */
        ttarch_wr_u32(rdtx + rdo, 2u); rdo += 4u;   /* platform PC = 2 */
        ttarch_wr_u32(rdtx + rdo, 14u); rdo += 4u;  /* mName block */
        ttarch_wr_u32(rdtx + rdo, 6u); rdo += 4u;
        memcpy(rdtx + rdo, "ret_tx", 6u); rdo += 6u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 8u;   /* mImportName */
        rdo += 5u;
        ttarch_wr_u32(rdtx + rdo, 1u); rdo += 4u;   /* mip_levels */
        ttarch_wr_u32(rdtx + rdo, 4u); rdo += 4u;   /* width */
        ttarch_wr_u32(rdtx + rdo, 4u); rdo += 4u;   /* height */
        ttarch_wr_u32(rdtx + rdo, 1u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 1u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, TWD_T3_FMT_DXT1); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 1u); rdo += 20u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 8u;   /* swizzle */
        rdo += 36u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 8u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 8u;
        ttarch_wr_u32(rdtx + rdo, 1u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 0u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 0u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 0u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 1u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 4u;
        ttarch_wr_u32(rdtx + rdo, 8u); rdo += 4u;
        ttarch_wr_u32(rdtx + rd_def_off, (uint32_t)(rdo - rd_start));
        ttarch_wr_u32(rdtx + rd_async_off, 8u);
        rdo += 8u;
        twd_d3dtx_image_t rimg;
        TWD_CHECK(twd_d3dtx_parse_memory(rdtx, rdo, &rimg) == 0);
        TWD_CHECK(rimg.platform == 2 && strcmp(rimg.name, "ret_tx") == 0);
        twd_d3dtx_free(&rimg);

        uint8_t rsc[128];
        memset(rsc, 0, sizeof(rsc));
        size_t rso = 0u;
        memcpy(rsc + rso, "6VSM", 4u); rso += 4u;
        size_t rs_def = rso; rso += 4u;
        rso += 8u;
        ttarch_wr_u32(rsc + rso, 0u); rso += 4u;
        size_t rs_start = rso;
        rsc[rso++] = 0x30u; /* retail mbHidden=0 with upper flag bits */
        ttarch_wr_u32(rsc + rso, 16u); rso += 4u;
        ttarch_wr_u32(rsc + rso, 8u); rso += 4u;
        memcpy(rsc + rso, "ui.scene", 8u); rso += 8u;
        ttarch_wr_u32(rsc + rso, 8u); rso += 4u; /* mReferencedScenes */
        rso += 4u;
        ttarch_wr_u32(rsc + rso, 8u); rso += 4u; /* mAgentList block (0 agents) */
        ttarch_wr_u32(rsc + rso, 0u); rso += 4u;
        ttarch_wr_u32(rsc + rs_def, (uint32_t)(rso - rs_start));
        twd_scene_t rscene;
        TWD_CHECK(twd_scene_parse_memory(rsc, rso, &rscene) == 0);
        TWD_CHECK(rscene.hidden == 0 && strcmp(rscene.name, "ui.scene") == 0);
        twd_scene_free(&rscene);

        uint8_t rps[128];
        memset(rps, 0, sizeof(rps));
        size_t rpo = 0u;
        memcpy(rps + rpo, "6VSM", 4u); rpo += 4u;
        size_t rp_def = rpo; rpo += 4u;
        rpo += 8u;
        ttarch_wr_u32(rps + rpo, 0u); rpo += 4u;
        size_t rp_start = rpo;
        ttarch_wr_u32(rps + rpo, 2u); rpo += 4u;
        ttarch_wr_u32(rps + rpo, 0u); rpo += 4u;
        size_t rp_bsz = rpo; rpo += 4u;
        ttarch_wr_u32(rps + rpo, 0u); rpo += 4u;
        ttarch_wr_u32(rps + rpo, 1u); rpo += 4u;
        ttarch_wr_u64(rps + rpo, 0x73e09e0f84717f0aULL); rpo += 8u; /* Handle<D3DMesh> */
        ttarch_wr_u32(rps + rpo, 1u); rpo += 4u;
        ttarch_wr_u64(rps + rpo, twd_crc64(0ULL, "MeshKey")); rpo += 8u;
        ttarch_wr_u64(rps + rpo, 0x123456789ABCDEF0ULL); rpo += 8u;
        /* Retail body_size includes its own 4-byte length field */
        ttarch_wr_u32(rps + rp_bsz, (uint32_t)(rpo - rp_bsz));
        ttarch_wr_u32(rps + rp_def, (uint32_t)(rpo - rp_start));
        twd_propset_t ps_ret;
        TWD_CHECK(twd_propset_parse_memory(rps, rpo, &ps_ret) == 0);
        TWD_CHECK(ps_ret.entry_count == 1u);
        TWD_CHECK(ps_ret.entries[0].val.sym == 0x123456789ABCDEF0ULL);
        twd_propset_free(&ps_ret);

        /* Retail-style async UNORM16 D3DMesh with mMeshData scanned past internal block + tail descriptors */
        uint8_t adm[768];
        memset(adm, 0, sizeof(adm));
        size_t ao = 0u;
        memcpy(adm + ao, "6VSM", 4u); ao += 4u;
        size_t a_def = ao; ao += 4u;
        ao += 4u;
        size_t a_async = ao; ao += 4u;
        ttarch_wr_u32(adm + ao, 0u); ao += 4u;
        size_t a_start = ao;
        ttarch_wr_u32(adm + ao, 12u); ao += 4u;
        ttarch_wr_u32(adm + ao, 4u); ao += 4u;
        memcpy(adm + ao, "quad", 4u); ao += 4u;
        ttarch_wr_u32(adm + ao, 55u); ao += 4u; /* mVersion */
        adm[ao++] = 0x30u;                      /* mbHasProps */
        { float s1 = 1.0f; memcpy(adm + ao, &s1, 4u); } ao += 4u;
        ao += 4u + 8u;
        ao += 16u; /* simulated mInternalResources block before mMeshData */
        size_t md_off = ao; ao += 4u; /* mMeshData blk_sz */
        size_t lod_off = ao; ao += 4u;
        ttarch_wr_u32(adm + ao, 1u); ao += 4u; /* 1 LOD */
        /* b0 (size 4 + 4 + 92 = 100) */
        ttarch_wr_u32(adm + ao, 100u); ao += 4u;
        ttarch_wr_u32(adm + ao, 1u); ao += 4u;
        ao += 52u;
        ttarch_wr_u32(adm + ao, 0u); ao += 4u;
        ttarch_wr_u32(adm + ao, 0u); ao += 4u;
        ttarch_wr_u32(adm + ao, 1u); ao += 4u;
        ttarch_wr_u32(adm + ao, 3u); ao += 4u;
        ao += 24u;
        ttarch_wr_u32(adm + ao, 8u); ao += 8u; /* b1 empty */
        ao += 92u; /* lod scalars */
        ttarch_wr_u32(adm + lod_off, (uint32_t)(ao - lod_off));
        for (int ci = 0; ci < 7; ++ci) { ttarch_wr_u32(adm + ao, 8u); ao += 8u; }
        /* T3MeshData bbox(24) + bsphere(20) + endian(4) + posScale(12) + posWScale(12) + posOffset(12) */
        {
            float psc[3] = {4.0f, 4.0f, 0.0f};
            float pof[3] = {-2.0f, -2.0f, 0.0f};
            memcpy(adm + ao + 48u, psc, sizeof(psc));
            memcpy(adm + ao + 72u, pof, sizeof(pof));
        }
        ao += 84u;
        /* Tail descriptors: IB(3*2=6B) + VB pos(3*8=24B) + VB uv(3*4=12B) = 42B async */
        ttarch_wr_u32(adm + ao + 4u, 16u); ttarch_wr_u32(adm + ao + 8u, 2u);
        ttarch_wr_u32(adm + ao + 12u, 3u); ttarch_wr_u32(adm + ao + 16u, 2u); ao += 20u;
        ttarch_wr_u32(adm + ao + 4u, 26u); ttarch_wr_u32(adm + ao + 8u, 9u);
        ttarch_wr_u32(adm + ao + 12u, 3u); ttarch_wr_u32(adm + ao + 16u, 8u); ao += 20u;
        ttarch_wr_u32(adm + ao + 4u, 24u); ttarch_wr_u32(adm + ao + 8u, 9u);
        ttarch_wr_u32(adm + ao + 12u, 3u); ttarch_wr_u32(adm + ao + 16u, 4u); ao += 20u;
        ttarch_wr_u32(adm + md_off, (uint32_t)(ao - md_off));
        ttarch_wr_u32(adm + a_def, (uint32_t)(ao - a_start));
        ttarch_wr_u32(adm + a_async, 42u);
        /* Async pool: 3 u16 indices (0,1,2) + 3 UNORM16x4 verts + 3 UNORM16x2 uvs */
        ttarch_wr_u16(adm + ao + 0u, 0u); ttarch_wr_u16(adm + ao + 2u, 1u); ttarch_wr_u16(adm + ao + 4u, 2u);
        ao += 6u;
        ttarch_wr_u16(adm + ao + 0u, 65535u); ttarch_wr_u16(adm + ao + 2u, 65535u);
        ttarch_wr_u16(adm + ao + 8u, 0u); ttarch_wr_u16(adm + ao + 10u, 0u);
        ttarch_wr_u16(adm + ao + 16u, 65535u); ttarch_wr_u16(adm + ao + 18u, 0u);
        ao += 24u;
        ttarch_wr_u16(adm + ao + 0u, 65535u); ttarch_wr_u16(adm + ao + 2u, 0u);
        ao += 12u;

        twd_d3dmesh_t amesh;
        TWD_CHECK(twd_d3dmesh_parse_memory(adm, ao, &amesh) == 0);
        TWD_CHECK(amesh.vertex_count == 3u && amesh.vertex_stride == 20u);
        TWD_CHECK(amesh.index_count == 3u && amesh.index_stride == 2u);
        float vx0 = 0.0f, vy0 = 0.0f;
        memcpy(&vx0, amesh.vertex_data + 0u, 4u);
        memcpy(&vy0, amesh.vertex_data + 4u, 4u);
        TWD_CHECK(vx0 > 1.99f && vx0 < 2.01f && vy0 > 1.99f && vy0 < 2.01f);
        twd_d3dmesh_free(&amesh);

        /* Synthetic retail Scene AgentAttachInfo (PW_ATTACH) + 0x30/0x31 bool + Render Axis Scale + mounted CRC64 */
        uint8_t ascene[320];
        memset(ascene, 0, sizeof(ascene));
        size_t aso = 0u;
        memcpy(ascene + aso, "6VSM", 4u); aso += 4u;
        size_t as_def = aso; aso += 4u;
        aso += 8u;
        ttarch_wr_u32(ascene + aso, 0u); aso += 4u;
        size_t as_start = aso;
        ascene[aso++] = 0x30u; /* scene visible */
        ttarch_wr_u32(ascene + aso, 15u); aso += 4u;
        ttarch_wr_u32(ascene + aso, 7u); aso += 4u;
        memcpy(ascene + aso, "a.scene", 7u); aso += 7u;
        ttarch_wr_u32(ascene + aso, 8u); aso += 8u; /* empty refs */
        size_t al_blk = aso; aso += 4u;
        ttarch_wr_u32(ascene + aso, 1u); aso += 4u; /* 1 agent */
        ttarch_wr_u32(ascene + aso, 12u); aso += 4u;
        ttarch_wr_u32(ascene + aso, 4u); aso += 4u;
        memcpy(ascene + aso, "logo", 4u); aso += 4u;
        size_t ap_start = aso;
        ttarch_wr_u32(ascene + aso, 2u); aso += 4u;
        ttarch_wr_u32(ascene + aso, 0u); aso += 4u;
        size_t ap_bsz = aso; aso += 4u;
        ttarch_wr_u32(ascene + aso, 0u); aso += 4u; /* 0 parents */
        ttarch_wr_u32(ascene + aso, 3u); aso += 4u; /* bool + vec3 + attach */
        /* Group 1: retail bool 0x30 (not hidden -> visible = 1) */
        ttarch_wr_u64(ascene + aso, 0x9004c5587575d6c0ULL); aso += 8u;
        ttarch_wr_u32(ascene + aso, 1u); aso += 4u;
        ttarch_wr_u64(ascene + aso, 0x2aa2de83fb51649cULL); aso += 8u;
        ascene[aso++] = 0x30u;
        /* Group 2: Render Axis Scale */
        ttarch_wr_u64(ascene + aso, 0x394c43af4ff52c94ULL); aso += 8u;
        ttarch_wr_u32(ascene + aso, 1u); aso += 4u;
        ttarch_wr_u64(ascene + aso, twd_crc64(0ULL, "Render Axis Scale")); aso += 8u;
        { float sc3[3] = {1.5f, 1.5f, 1.0f}; memcpy(ascene + aso, sc3, 12u); } aso += 12u;
        /* Group 3: PW_ATTACH (parent="par_grp", pos=(-4.5f, 0.75f, 0.0f)) */
        ttarch_wr_u64(ascene + aso, 0x383aeb196c60831bULL); aso += 8u;
        ttarch_wr_u32(ascene + aso, 1u); aso += 4u;
        ttarch_wr_u64(ascene + aso, 0xcdab21b527f20135ULL); aso += 8u;
        ttarch_wr_u32(ascene + aso, 15u); aso += 4u;
        ttarch_wr_u32(ascene + aso, 7u); aso += 4u;
        memcpy(ascene + aso, "par_grp", 7u); aso += 7u;
        ttarch_wr_u64(ascene + aso, 0ULL); aso += 8u;
        ttarch_wr_u32(ascene + aso, 32u); aso += 4u;
        {
            float qt[7] = {0.0f, 0.0f, 0.0f, 1.0f, -4.5f, 0.75f, 0.0f};
            memcpy(ascene + aso, qt, sizeof(qt));
        }
        aso += 28u;
        ttarch_wr_u32(ascene + ap_bsz, (uint32_t)(aso - ap_bsz));
        ttarch_wr_u32(ascene + al_blk, (uint32_t)(aso - al_blk));
        ttarch_wr_u32(ascene + as_def, (uint32_t)(aso - as_start));
        (void)ap_start;

        twd_scene_t ps_sc;
        TWD_CHECK(twd_scene_parse_memory(ascene, aso, &ps_sc) == 0);
        TWD_CHECK(ps_sc.agent_count == 1u);
        TWD_CHECK(ps_sc.agents[0].visible == 1);
        TWD_CHECK(strcmp(ps_sc.agents[0].parent_name, "par_grp") == 0);
        TWD_CHECK(ps_sc.agents[0].pos[0] < -4.49f && ps_sc.agents[0].pos[0] > -4.51f);
        TWD_CHECK(ps_sc.agents[0].pos[1] > 0.74f && ps_sc.agents[0].pos[1] < 0.76f);
        TWD_CHECK(ps_sc.agents[0].scale[0] > 1.49f && ps_sc.agents[0].scale[0] < 1.51f);
        twd_scene_free(&ps_sc);

        /* Re-verify twd_ttarch2_exists_mounted & twd_ttarch2_lookup_mounted_crc64_alloc on mounted archive */
        static const char k_mtxt[] = "crc_ok";
        uint64_t mc_crc = twd_crc64(0ULL, "crc_probe.txt");
        twd_ttarch2_archive_t *mem_arc = NULL;
        {
            uint8_t nbuf[128];
            memset(nbuf, 0, sizeof(nbuf));
            memcpy(nbuf, "NCTT", 4u);
            ttarch_wr_u64(nbuf + 4u, 12u + 28u + 16u + 6u);
            uint8_t *t = nbuf + 12u;
            memcpy(t, "4ATT", 4u);
            ttarch_wr_u32(t + 4u, 16u);
            ttarch_wr_u32(t + 8u, 1u);
            ttarch_wr_u64(t + 12u, mc_crc);
            ttarch_wr_u32(t + 28u, 6u);
            memcpy(t + 40u, "crc_probe.txt", 14u);
            memcpy(t + 56u, k_mtxt, 6u);
            mem_arc = twd_ttarch2_open_memory(nbuf, 12u + 12u + 28u + 16u + 6u);
        }
        TWD_CHECK(mem_arc != NULL);
        TWD_CHECK(twd_asset_mount_ttarch2(mem_arc) == 0);
        TWD_CHECK(twd_ttarch2_exists_mounted("crc_probe.txt") == 1);
        TWD_CHECK(twd_ttarch2_exists_mounted("nonexistent_xyz.txt") == 0);
        size_t lcsz = 0u;
        void *lcbuf = twd_ttarch2_lookup_mounted_crc64_alloc(mc_crc, &lcsz);
        TWD_CHECK(lcbuf != NULL && lcsz == 6u && memcmp(lcbuf, k_mtxt, 6u) == 0);
        twd_ttarch2_free(lcbuf);
        twd_asset_unmount_ttarch2(mem_arc);
        twd_ttarch2_close(mem_arc);

        /* Synthetic LanguageDB (.landb) + Lua 5.2 closure/upval/concat/eq/forloop bytecode tests */
        uint8_t ldb[256];
        memset(ldb, 0, sizeof(ldb));
        size_t ldo = 0u;
        memcpy(ldb + ldo, "6VSM", 4u); ldo += 4u;
        size_t l_def = ldo; ldo += 4u;
        ldo += 8u;
        ttarch_wr_u32(ldb + ldo, 0u); ldo += 4u;
        size_t l_start = ldo;
        ttarch_wr_u32(ldb + ldo, 8u); ldo += 4u;
        ttarch_wr_u32(ldb + ldo, 4u); ldo += 4u;
        ttarch_wr_u32(ldb + ldo, 8u); ldo += 4u;
        ttarch_wr_u32(ldb + ldo, 1u); ldo += 4u; /* 1 entry */
        size_t l_arr = ldo; ldo += 4u;
        ttarch_wr_u32(ldb + ldo, 0x20u); ldo += 4u;
        ttarch_wr_u32(ldb + ldo, 0x17a04004u); ldo += 4u;
        ldo += 16u; /* anim crc64 + extra id/pad */
        for (int bi = 0; bi < 3; ++bi) { ttarch_wr_u32(ldb + ldo, 8u); ldo += 8u; }
        ldo += 4u;
        size_t t_blk = ldo; ldo += 4u;
        ttarch_wr_u32(ldb + ldo, 8u); ldo += 8u; /* empty speech */
        static const char k_lb_raw[] = "^font:X^Click ^<img:a>^to Begin  ";
        uint32_t k_lb_len = (uint32_t)(sizeof(k_lb_raw) - 1u);
        ttarch_wr_u32(ldb + ldo, 8u + k_lb_len); ldo += 4u;
        ttarch_wr_u32(ldb + ldo, k_lb_len); ldo += 4u;
        memcpy(ldb + ldo, k_lb_raw, k_lb_len); ldo += k_lb_len;
        ttarch_wr_u32(ldb + t_blk, (uint32_t)(ldo - t_blk));
        ttarch_wr_u32(ldb + ldo, 8u); ldo += 8u; /* trailing blk */
        ttarch_wr_u32(ldb + l_arr, (uint32_t)(ldo - l_arr));
        ttarch_wr_u32(ldb + l_def, (uint32_t)(ldo - l_start));

        twd_landb_t plb;
        TWD_CHECK(twd_landb_parse_memory(ldb, ldo, &plb) == 0);
        TWD_CHECK(plb.entry_count == 1u);
        TWD_CHECK(twd_landb_find_text(&plb, 0x17a04004u) != NULL);
        char clean_lb[64];
        twd_landb_strip_markup("^font:A^Press <btn>  Start ", clean_lb, sizeof(clean_lb));
        TWD_CHECK(strcmp(clean_lb, "Press Start") == 0);
        twd_landb_free(&plb);

        /* Synthetic Lua 5.2 closure + OP_CLOSURE(37) + OP_CALL(29) returning value via OP_RETURN(31) */
        static const uint8_t k_lua52_closure[] = {
            0x1Bu, 'L', 'u', 'a', 0x52u, 0x00u, 0x01u, 0x04u, 0x04u, 0x04u, 0x04u, 0x00u,
            0x19u, 0x93u, 0x0Du, 0x0Au, 0x1Au, 0x0Au,
            /* Root proto: 4 insns: OP_CLOSURE(r0, p0); OP_CALL(r0, 1 arg->b=1, 2->c=2); OP_SETTABUP(u0, K0="ans", r0); OP_RETURN */
            0,0,0,0, 0,0,0,0, 0, 0, 4,
            4,0,0,0,
            0x25u, 0x00u, 0x00u, 0x00u, /* OP_CLOSURE r0, p0 (bx=0) */
            0x1Du, 0x80u, 0x80u, 0x00u, /* OP_CALL r0, b=1 (0 args), c=2 (1 ret) */
            0x08u, 0x00u, 0x00u, 0x80u, /* OP_SETTABUP u0, b=256("ans"), c=0 */
            0x1Fu, 0x00u, 0x80u, 0x00u, /* OP_RETURN */
            /* 1 constant: "ans" */
            1,0,0,0, 4, 4,0,0,0, 'a','n','s',0,
            /* 1 child proto: */
            1,0,0,0,
            0,0,0,0, 0,0,0,0, 0, 0, 2,
            2,0,0,0,
            0x01u, 0x00u, 0x00u, 0x00u, /* OP_LOADK r0, K0=99 */
            0x1Fu, 0x00u, 0x00u, 0x01u, /* OP_RETURN r0, b=2 (1 val) */
            1,0,0,0, 3, 0x00u, 0x00u, 0xC6u, 0x42u, /* float 99.0f = 0x42c60000 */
            0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, /* sub proto debug */
            0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0  /* root upvals/debug */
        };
        twd_lua_vm_t *cv = twd_lua_vm_create();
        TWD_CHECK(cv != NULL);
        TWD_CHECK(twd_lua_vm_exec_buffer(cv, k_lua52_closure, sizeof(k_lua52_closure), "cl.lc") == 0);
        const twd_lua_val_t *ansv = twd_lua_vm_get_global(cv, "ans");
        TWD_CHECK(ansv != NULL && ansv->kind == TWD_LUA_T_NUM && ansv->u.num == 99.0f);
        twd_lua_vm_destroy(cv);

        /* Direct twd_lua_vm_call_global check on a Lua-defined closure */
        {
            static const uint8_t k_lua52_fn[] = {
                0x1Bu, 'L', 'u', 'a', 0x52u, 0x00u, 0x01u, 0x04u, 0x04u, 0x04u, 0x04u, 0x00u,
                0x19u, 0x93u, 0x0Du, 0x0Au, 0x1Au, 0x0Au,
                0,0,0,0, 0,0,0,0, 0, 0, 2,
                3,0,0,0,
                0x25u, 0x00u, 0x00u, 0x00u, /* OP_CLOSURE r0, p0 (bx=0) */
                0x08u, 0x00u, 0x00u, 0x80u, /* OP_SETTABUP u0, K0="fn", r0 */
                0x1Fu, 0x00u, 0x80u, 0x00u, /* OP_RETURN */
                1,0,0,0, 4, 3,0,0,0, 'f','n',0,
                1,0,0,0,
                0,0,0,0, 0,0,0,0, 0, 0, 2,
                2,0,0,0,
                0x01u, 0x00u, 0x00u, 0x00u, /* OP_LOADK r0, K0=77 */
                0x1Fu, 0x00u, 0x00u, 0x01u, /* OP_RETURN r0, b=2 */
                1,0,0,0, 3, 0x00u, 0x00u, 0x9Au, 0x42u, /* float 77.0f = 0x429a0000 */
                0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
                0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
            };
            twd_lua_vm_t *fv = twd_lua_vm_create();
            TWD_CHECK(fv != NULL);
            TWD_CHECK(twd_lua_vm_exec_buffer(fv, k_lua52_fn, sizeof(k_lua52_fn), "fn.lc") == 0);
            twd_lua_val_t f_ret;
            memset(&f_ret, 0, sizeof(f_ret));
            TWD_CHECK(twd_lua_vm_call_global(fv, "fn", 0, NULL, &f_ret) == 0);
            TWD_CHECK(f_ret.kind == TWD_LUA_T_NUM && f_ret.u.num == 77.0f);
            twd_lua_vm_destroy(fv);
        }

        /* Synthetic SFNT font embedded in 6VSM .font mTtfData + scanline rasterization check */
        {
            uint8_t sfnt[512];
            memset(sfnt, 0, sizeof(sfnt));
            /* Table offsets inside SFNT (header=12 + 7*16=124) */
            enum {
                OFF_CMAP = 124, LEN_CMAP = 44,
                OFF_GLYF = 168, LEN_GLYF = 32,
                OFF_HEAD = 200, LEN_HEAD = 54,
                OFF_HHEA = 254, LEN_HHEA = 36,
                OFF_HMTX = 290, LEN_HMTX = 8,
                OFF_LOCA = 298, LEN_LOCA = 12,
                OFF_MAXP = 310, LEN_MAXP = 6,
                SFNT_SZ  = 316
            };
            static const char *const k_tags[7] = {"cmap","glyf","head","hhea","hmtx","loca","maxp"};
            static const uint32_t k_offs[7] = {OFF_CMAP,OFF_GLYF,OFF_HEAD,OFF_HHEA,OFF_HMTX,OFF_LOCA,OFF_MAXP};
            static const uint32_t k_lens[7] = {LEN_CMAP,LEN_GLYF,LEN_HEAD,LEN_HHEA,LEN_HMTX,LEN_LOCA,LEN_MAXP};
            /* SFNT 0x00010000 header */
            sfnt[1] = 1u; sfnt[5] = 7u;
            for (int ti = 0; ti < 7; ++ti) {
                uint8_t *tr = sfnt + 12u + (size_t)ti * 16u;
                memcpy(tr, k_tags[ti], 4u);
                tr[8]  = (uint8_t)((k_offs[ti] >> 24u) & 0xFFu);
                tr[9]  = (uint8_t)((k_offs[ti] >> 16u) & 0xFFu);
                tr[10] = (uint8_t)((k_offs[ti] >> 8u) & 0xFFu);
                tr[11] = (uint8_t)(k_offs[ti] & 0xFFu);
                tr[14] = (uint8_t)((k_lens[ti] >> 8u) & 0xFFu);
                tr[15] = (uint8_t)(k_lens[ti] & 0xFFu);
            }
            /* cmap: v0, 1 subtable at +12 (pid=3, eid=1), fmt 4 (len 32, 2 segs: 'A' & 0xFFFF) */
            sfnt[OFF_CMAP + 3] = 1u;
            sfnt[OFF_CMAP + 5] = 3u; sfnt[OFF_CMAP + 7] = 1u; sfnt[OFF_CMAP + 11] = 12u;
            uint8_t *cm = sfnt + OFF_CMAP + 12u;
            cm[1] = 4u; cm[3] = 32u; cm[7] = 4u; /* fmt=4, len=32, segCountX2=4 */
            cm[15] = 'A'; cm[16] = 0xFFu; cm[17] = 0xFFu; /* endCount */
            cm[21] = 'A'; cm[22] = 0xFFu; cm[23] = 0xFFu; /* startCount */
            /* idDelta[0] = 1 - 'A' = -64 = 0xFFC0, idDelta[1] = 1 */
            cm[24] = 0xFFu; cm[25] = 0xC0u; cm[27] = 1u;
            /* glyf gid1: 1 contour, bbox(100,0..900,800), endPts[0]=2, inst=0, flags=1,1,1 */
            uint8_t *gl = sfnt + OFF_GLYF;
            gl[1] = 1u; gl[3] = 100u; gl[6] = 0x03u; gl[7] = 0x84u; gl[8] = 0x03u; gl[9] = 0x20u;
            gl[11] = 2u; /* endPts[0]=2 */
            gl[14] = 1u; gl[15] = 1u; gl[16] = 1u; /* 3 on-curve 16-bit flags */
            /* dx = +100 (0x0064), +800 (0x0320), -400 (0xFE70) */
            gl[17] = 0x00u; gl[18] = 100u; gl[19] = 0x03u; gl[20] = 0x20u; gl[21] = 0xFEu; gl[22] = 0x70u;
            /* dy = 0, 0, +800 (0x0320) */
            gl[27] = 0x03u; gl[28] = 0x20u;
            /* head: unitsPerEm=1000 (0x03E8) @+18, indexToLocFormat=1 @+50 */
            sfnt[OFF_HEAD + 18] = 0x03u; sfnt[OFF_HEAD + 19] = 0xE8u;
            sfnt[OFF_HEAD + 51] = 1u;
            /* hhea: ascent=800(0x0320), descent=-200(0xFF38), numHMetrics=2 @+34 */
            sfnt[OFF_HHEA + 4] = 0x03u; sfnt[OFF_HHEA + 5] = 0x20u;
            sfnt[OFF_HHEA + 6] = 0xFFu; sfnt[OFF_HHEA + 7] = 0x38u;
            sfnt[OFF_HHEA + 35] = 2u;
            /* hmtx: gid0 & gid1 adv=600 (0x0258) */
            sfnt[OFF_HMTX + 0] = 0x02u; sfnt[OFF_HMTX + 1] = 0x58u;
            sfnt[OFF_HMTX + 4] = 0x02u; sfnt[OFF_HMTX + 5] = 0x58u;
            /* loca (long): [0, 0, 32] */
            sfnt[OFF_LOCA + 11] = 32u;
            /* maxp: numGlyphs=2 */
            sfnt[OFF_MAXP + 5] = 2u;

            uint8_t fblob[128 + SFNT_SZ];
            memset(fblob, 0, sizeof(fblob));
            size_t fo = 0u;
            memcpy(fblob + fo, "6VSM", 4u); fo += 4u;
            size_t f_def = fo; fo += 16u; /* def + dbg + async + typecnt */
            size_t f_start = fo;
            ttarch_wr_u32(fblob + fo, 11u); fo += 4u; /* mName blk: "TTF" */
            ttarch_wr_u32(fblob + fo, 3u); fo += 4u;
            memcpy(fblob + fo, "TTF", 3u); fo += 3u;
            fblob[fo++] = 1u; fo += 8u; /* mbUnicode=1, mHeight=0, mBase=0 */
            ttarch_wr_u32(fblob + fo, 8u); fo += 8u; /* mGlyphInfo (0) */
            ttarch_wr_u32(fblob + fo, 8u); fo += 8u; /* mTexturePages (0) */
            fo += 3u; /* 3 flags */
            ttarch_wr_u32(fblob + fo, 8u + SFNT_SZ); fo += 4u;
            ttarch_wr_u32(fblob + fo, SFNT_SZ); fo += 4u;
            memcpy(fblob + fo, sfnt, SFNT_SZ); fo += SFNT_SZ;
            { float bp = 24.0f; memcpy(fblob + fo, &bp, 4u); fo += 4u; }
            ttarch_wr_u32(fblob + fo, 8u); fo += 8u;
            ttarch_wr_u32(fblob + f_def, (uint32_t)(fo - f_start));

            twd_font_t ttf_f;
            TWD_CHECK(twd_font_parse_memory(fblob, fo, &ttf_f) == 0);
            TWD_CHECK(ttf_f.has_ttf_data == 1 && ttf_f.ttf_ctx != NULL);
            TWD_CHECK(ttf_f.height > 15.0f && ttf_f.base > 10.0f);

            twd_gfx_desc_t fgd;
            memset(&fgd, 0, sizeof(fgd));
            fgd.width = 64u;
            fgd.height = 64u;
            fgd.preferred_backend = TWD_GFX_BACKEND_NONE;
            twd_gfx_device_t *fgdev = twd_gfx_device_create(&fgd);
            TWD_CHECK(fgdev != NULL);
            static const float k_blk[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            static const uint8_t k_wht[4] = {255u, 255u, 255u, 255u};
            twd_gfx_clear(fgdev, k_blk, 1.0f, 0u);
            float adv = twd_font_draw_text(fgdev, &ttf_f, 4.0f, 4.0f, 1.0f, k_wht, "A");
            TWD_CHECK(adv > 5.0f);
            size_t bbsz = 0u;
            const uint8_t *bb = twd_gfx_backbuffer_data(fgdev, NULL, NULL, &bbsz);
            int lit = 0;
            for (size_t pi = 0u; pi + 3u < bbsz; pi += 4u) {
                if (bb[pi] > 128u && bb[pi + 1u] > 128u && bb[pi + 2u] > 128u) { lit++; }
            }
            TWD_CHECK(lit > 10);
            twd_gfx_device_destroy(fgdev);
            twd_font_free(&ttf_f);
        }

        /* Synthetic OpenType CFF ('OTTO' / 'CFF ') font in 6VSM .font mTtfData */
        {
            static const uint8_t k_cff[44] = {
                1u, 0u, 4u, 1u,                                 /* CFF header (off=0..4) */
                0u, 1u, 1u, 1u, 2u, 'F',                        /* Name INDEX "F" (off=4..10) */
                0u, 1u, 1u, 1u, 3u, 160u, 17u,                  /* Top DICT INDEX: CharStrings=21 (160-139) (off=10..17) */
                0u, 0u,                                         /* String INDEX (off=17..19) */
                0u, 0u,                                         /* Global Subr INDEX (off=19..21) */
                0u, 2u, 1u, 1u, 2u, 18u,                        /* CharStrings INDEX hdr: cnt=2 (off=21..27) */
                14u,                                            /* gid0: endchar */
                239u, 139u, 21u,                                /* gid1: 100 0 rmoveto */
                28u, 0x02u, 0xBCu, 6u,                          /* +700 hlineto */
                28u, 0x02u, 0xBCu, 7u,                          /* +700 vlineto */
                28u, 0xFDu, 0x44u, 6u,                          /* -700 hlineto */
                14u                                             /* endchar */
            };
            uint8_t otf_buf[384];
            memset(otf_buf, 0, sizeof(otf_buf));
            enum {
                O_CFF  = 108, L_CFF  = 44,
                O_CMAP = 152, L_CMAP = 44,
                O_HEAD = 196, L_HEAD = 54,
                O_HHEA = 250, L_HHEA = 36,
                O_HMTX = 286, L_HMTX = 8,
                O_MAXP = 294, L_MAXP = 6,
                O_TOT  = 300
            };
            static const char *const k_otags[6] = {"CFF ","cmap","head","hhea","hmtx","maxp"};
            static const uint32_t k_ooffs[6] = {O_CFF,O_CMAP,O_HEAD,O_HHEA,O_HMTX,O_MAXP};
            static const uint32_t k_olens[6] = {L_CFF,L_CMAP,L_HEAD,L_HHEA,L_HMTX,L_MAXP};
            memcpy(otf_buf, "OTTO", 4u);
            otf_buf[5] = 6u;
            for (int ti = 0; ti < 6; ++ti) {
                uint8_t *tr = otf_buf + 12u + (size_t)ti * 16u;
                memcpy(tr, k_otags[ti], 4u);
                tr[10] = (uint8_t)((k_ooffs[ti] >> 8u) & 0xFFu);
                tr[11] = (uint8_t)(k_ooffs[ti] & 0xFFu);
                tr[14] = (uint8_t)((k_olens[ti] >> 8u) & 0xFFu);
                tr[15] = (uint8_t)(k_olens[ti] & 0xFFu);
            }
            memcpy(otf_buf + O_CFF, k_cff, L_CFF);
            otf_buf[O_CMAP + 3] = 1u;
            otf_buf[O_CMAP + 5] = 3u; otf_buf[O_CMAP + 7] = 1u; otf_buf[O_CMAP + 11] = 12u;
            otf_buf[O_CMAP + 13] = 4u; otf_buf[O_CMAP + 15] = 32u; otf_buf[O_CMAP + 19] = 4u;
            otf_buf[O_CMAP + 27] = 'A'; otf_buf[O_CMAP + 28] = 0xFFu; otf_buf[O_CMAP + 29] = 0xFFu;
            otf_buf[O_CMAP + 33] = 'A'; otf_buf[O_CMAP + 34] = 0xFFu; otf_buf[O_CMAP + 35] = 0xFFu;
            otf_buf[O_CMAP + 36] = 0xFFu; otf_buf[O_CMAP + 37] = 0xC0u; otf_buf[O_CMAP + 39] = 1u;
            otf_buf[O_HEAD + 18] = 0x03u; otf_buf[O_HEAD + 19] = 0xE8u;
            otf_buf[O_HHEA + 4] = 0x03u; otf_buf[O_HHEA + 5] = 0x20u;
            otf_buf[O_HHEA + 6] = 0xFFu; otf_buf[O_HHEA + 7] = 0x38u;
            otf_buf[O_HHEA + 35] = 2u;
            otf_buf[O_HMTX + 0] = 0x02u; otf_buf[O_HMTX + 1] = 0x58u;
            otf_buf[O_HMTX + 4] = 0x02u; otf_buf[O_HMTX + 5] = 0x58u;
            otf_buf[O_MAXP + 5] = 2u;

            uint8_t ob[128 + O_TOT];
            memset(ob, 0, sizeof(ob));
            size_t oo = 0u;
            memcpy(ob + oo, "6VSM", 4u); oo += 4u;
            size_t o_def = oo; oo += 16u;
            size_t o_start = oo;
            ttarch_wr_u32(ob + oo, 11u); oo += 4u;
            ttarch_wr_u32(ob + oo, 3u); oo += 4u;
            memcpy(ob + oo, "OTF", 3u); oo += 3u;
            ob[oo++] = 1u; oo += 8u;
            ttarch_wr_u32(ob + oo, 8u); oo += 8u;
            ttarch_wr_u32(ob + oo, 8u); oo += 8u;
            oo += 3u;
            ttarch_wr_u32(ob + oo, 8u + O_TOT); oo += 4u;
            ttarch_wr_u32(ob + oo, O_TOT); oo += 4u;
            memcpy(ob + oo, otf_buf, O_TOT); oo += O_TOT;
            { float bp = 24.0f; memcpy(ob + oo, &bp, 4u); oo += 4u; }
            ttarch_wr_u32(ob + oo, 8u); oo += 8u;
            ttarch_wr_u32(ob + o_def, (uint32_t)(oo - o_start));

            twd_font_t otf_f;
            TWD_CHECK(twd_font_parse_memory(ob, oo, &otf_f) == 0);
            TWD_CHECK(otf_f.has_ttf_data == 1 && otf_f.ttf_ctx != NULL);
            twd_gfx_desc_t ogd;
            memset(&ogd, 0, sizeof(ogd));
            ogd.width = 64u; ogd.height = 64u;
            ogd.preferred_backend = TWD_GFX_BACKEND_NONE;
            twd_gfx_device_t *ogdev = twd_gfx_device_create(&ogd);
            TWD_CHECK(ogdev != NULL);
            static const float k_oblk[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            static const uint8_t k_owht[4] = {255u, 255u, 255u, 255u};
            twd_gfx_clear(ogdev, k_oblk, 1.0f, 0u);
            float oadv = twd_font_draw_text(ogdev, &otf_f, 4.0f, 4.0f, 1.0f, k_owht, "A");
            TWD_CHECK(oadv > 5.0f);
            size_t obbsz = 0u;
            const uint8_t *obb = twd_gfx_backbuffer_data(ogdev, NULL, NULL, &obbsz);
            int olit = 0;
            for (size_t pi = 0u; pi + 3u < obbsz; pi += 4u) {
                if (obb[pi] > 128u && obb[pi + 1u] > 128u && obb[pi + 2u] > 128u) { olit++; }
            }
            TWD_CHECK(olit > 40);
            twd_gfx_device_destroy(ogdev);
            twd_font_free(&otf_f);
        }

        /* Z-buffer triangle occlusion (twd_gfx_draw_triangle_z) + twd_d3dmesh_draw_camera + fmt=41 UNorm10_10_10_2 */
        {
            twd_gfx_desc_t zgd;
            memset(&zgd, 0, sizeof(zgd));
            zgd.width = 64u;
            zgd.height = 64u;
            zgd.preferred_backend = TWD_GFX_BACKEND_NONE;
            twd_gfx_device_t *zgdev = twd_gfx_device_create(&zgd);
            TWD_CHECK(zgdev != NULL);
            static const float k_zblk[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            twd_gfx_clear(zgdev, k_zblk, 1.0f, 0u);
            twd_gfx_vertex2d_t t_near[3] = {
                {10.0f, 10.0f, 2.0f, 0.0f, 0.0f, {220u, 20u, 20u, 255u}},
                {54.0f, 10.0f, 2.0f, 0.0f, 0.0f, {220u, 20u, 20u, 255u}},
                {32.0f, 54.0f, 2.0f, 0.0f, 0.0f, {220u, 20u, 20u, 255u}}
            };
            twd_gfx_vertex2d_t t_far[3] = {
                {10.0f, 10.0f, 8.0f, 0.0f, 0.0f, {20u, 20u, 240u, 255u}},
                {54.0f, 10.0f, 8.0f, 0.0f, 0.0f, {20u, 20u, 240u, 255u}},
                {32.0f, 54.0f, 8.0f, 0.0f, 0.0f, {20u, 20u, 240u, 255u}}
            };
            TWD_CHECK(twd_gfx_draw_triangle_z(zgdev, NULL, t_near) == 0);
            TWD_CHECK(twd_gfx_draw_triangle_z(zgdev, NULL, t_far) == 0);
            uint32_t zw = 0u;
            const uint8_t *zbb = twd_gfx_backbuffer_data(zgdev, &zw, NULL, NULL);
            const uint8_t *mid = zbb + (32u * zw + 32u) * 4u;
            /* Near red triangle (z=2) must occlude far blue triangle (z=8) */
            TWD_CHECK(mid[0] > 180u && mid[2] < 40u);

            /* Build synthetic MSV6 D3DMesh with fmt=41 packed pos + posWScale */
            uint8_t m41b[512];
            memset(m41b, 0, sizeof(m41b));
            size_t mo = 0u;
            memcpy(m41b + mo, "6VSM", 4u); mo += 4u;
            size_t m_def_off = mo; mo += 4u;
            mo += 4u; /* debug = 0 */
            size_t m_async_off = mo; mo += 4u;
            mo += 4u; /* type_count = 0 */
            size_t m_start = mo;
            ttarch_wr_u32(m41b + mo, 11u); mo += 4u;
            ttarch_wr_u32(m41b + mo, 3u); mo += 4u;
            memcpy(m41b + mo, "f41", 3u); mo += 3u;
            ttarch_wr_u32(m41b + mo, 55u); mo += 4u;
            mo += 1u; /* mbHasProps */
            { float one = 1.0f; memcpy(m41b + mo, &one, 4u); } mo += 4u;
            mo += 4u + 8u; /* uv_ver + lod_crc */
            mo += 4u + 1u; /* dep_cnt=0, has_cp=0 */
            size_t m41_md_off = mo; mo += 4u;
            size_t m41_md_st = mo;
            size_t m41_lod_off = mo; mo += 4u;
            size_t m41_lod_st = mo;
            ttarch_wr_u32(m41b + mo, 1u); mo += 4u;
            ttarch_wr_u32(m41b + mo, 8u); mo += 8u; /* b0 empty */
            ttarch_wr_u32(m41b + mo, 8u); mo += 8u; /* b1 empty */
            mo += 4u + 24u + 16u + 4u;
            { float f1 = 1.0f, f2 = 2.0f;
              memcpy(m41b + mo + 0u, &f1, 4u); memcpy(m41b + mo + 4u, &f1, 4u); memcpy(m41b + mo + 8u, &f1, 4u);
              memcpy(m41b + mo + 16u, &f2, 4u); /* pos_w_scale.y = 2.0 */
            }
            mo += 12u + 12u + 12u + 8u;
            ttarch_wr_u32(m41b + mo, 3u); mo += 8u;
            ttarch_wr_u32(m41b + m41_lod_off, (uint32_t)(mo - m41_lod_st) + 4u);
            for (int ci = 0; ci < 6; ++ci) { ttarch_wr_u32(m41b + mo, 8u); mo += 8u; }
            mo += 4u; /* mVertexStreams */
            { float f1 = 1.0f, f2 = 2.0f;
              memcpy(m41b + mo + 48u, &f1, 4u); memcpy(m41b + mo + 52u, &f1, 4u); memcpy(m41b + mo + 56u, &f1, 4u);
              memcpy(m41b + mo + 64u, &f2, 4u);
            }
            mo += 84u;
            /* 2 async buffer records (ib fmt=16 len=6, vb fmt=41 len=12) */
            ttarch_wr_u32(m41b + mo + 4u, 16u); ttarch_wr_u32(m41b + mo + 8u, 2u);
            ttarch_wr_u32(m41b + mo + 12u, 3u); ttarch_wr_u32(m41b + mo + 16u, 2u);
            mo += 20u;
            ttarch_wr_u32(m41b + mo + 4u, 41u); ttarch_wr_u32(m41b + mo + 8u, 9u);
            ttarch_wr_u32(m41b + mo + 12u, 3u); ttarch_wr_u32(m41b + mo + 16u, 4u);
            mo += 20u;
            ttarch_wr_u32(m41b + m41_md_off, (uint32_t)(mo - m41_md_st) + 4u);
            ttarch_wr_u32(m41b + m_def_off, (uint32_t)(mo - m_start));
            ttarch_wr_u32(m41b + m_async_off, 18u);
            /* Async payload: ib (0,1,2) + vb (w=2 -> y=4.0f..5.0f) */
            m41b[mo + 2] = 1u; m41b[mo + 4] = 2u; mo += 6u;
            ttarch_wr_u32(m41b + mo + 0u, (2u << 30u));
            ttarch_wr_u32(m41b + mo + 4u, 1023u | (2u << 30u));
            ttarch_wr_u32(m41b + mo + 8u, 512u | (1023u << 10u) | (2u << 30u));
            mo += 12u;

            twd_d3dmesh_t m41;
            TWD_CHECK(twd_d3dmesh_parse_memory(m41b, mo, &m41) == 0);
            TWD_CHECK(m41.vertex_count == 3u && m41.index_count == 3u && m41.vertex_stride == 12u);
            float v0y = 0.0f;
            memcpy(&v0y, m41.vertex_data + 4u, 4u);
            TWD_CHECK(v0y > 3.9f && v0y < 4.1f);

            static const float k_cam_p[3] = {0.5f, 4.5f, 4.0f};
            static const float k_obj_p[3] = {0.0f, 0.0f, 0.0f};
            static const uint8_t k_cam_tint[4] = {100u, 240u, 120u, 255u};
            twd_gfx_clear(zgdev, k_zblk, 1.0f, 0u);
            TWD_CHECK(twd_d3dmesh_draw_camera(zgdev, &m41, NULL, k_cam_p, 0.0f, 0.0f, 55.0f,
                                              k_obj_p, NULL, k_cam_tint) == 0);
            int cam_lit = 0;
            for (size_t pi = 0u; pi < 64u * 64u; ++pi) {
                if (zbb[pi * 4u + 1u] > 80u) cam_lit++;
            }
            TWD_CHECK(cam_lit > 10);
            twd_d3dmesh_free(&m41);

            /* MSV6 internal resources Material - Diffuse Texture CRC64 handle + textured camera draw */
            uint8_t mtex[512];
            memset(mtex, 0, sizeof(mtex));
            size_t to = 0u;
            memcpy(mtex + to, "6VSM", 4u); to += 4u;
            size_t t_def_off = to; to += 4u;
            to += 4u;
            size_t t_async_off = to; to += 4u;
            to += 4u;
            size_t t_start = to;
            ttarch_wr_u32(mtex + to, 11u); to += 4u;
            ttarch_wr_u32(mtex + to, 4u); to += 4u;
            memcpy(mtex + to, "mtex", 4u); to += 4u;
            ttarch_wr_u32(mtex + to, 55u); to += 4u;
            to += 1u;
            { float one = 1.0f; memcpy(mtex + to, &one, 4u); } to += 4u;
            to += 4u + 8u;
            to += 4u + 1u; /* dep_cnt=0, has_cp=0 */
            /* Inject CRC64("Material - Diffuse Texture") = 0x8648fa82d1dbee1a + diffuse handle */
            ttarch_wr_u32(mtex + to, 0xd1dbee1au); ttarch_wr_u32(mtex + to + 4u, 0x8648fa82u); to += 8u;
            ttarch_wr_u32(mtex + to, 0x9abcdef0u); ttarch_wr_u32(mtex + to + 4u, 0x12345678u); to += 8u;
            size_t t_md_off = to; to += 4u;
            size_t t_md_st = to;
            size_t t_lod_off = to; to += 4u;
            size_t t_lod_st = to;
            ttarch_wr_u32(mtex + to, 1u); to += 4u;
            ttarch_wr_u32(mtex + to, 8u); to += 8u;
            ttarch_wr_u32(mtex + to, 8u); to += 8u;
            to += 4u + 24u + 16u + 4u;
            { float f1 = 1.0f, f2 = 2.0f;
              memcpy(mtex + to + 0u, &f1, 4u); memcpy(mtex + to + 4u, &f1, 4u); memcpy(mtex + to + 8u, &f1, 4u);
              memcpy(mtex + to + 16u, &f2, 4u);
            }
            to += 12u + 12u + 12u + 8u;
            ttarch_wr_u32(mtex + to, 3u); to += 8u;
            ttarch_wr_u32(mtex + t_lod_off, (uint32_t)(to - t_lod_st) + 4u);
            for (int ci = 0; ci < 6; ++ci) { ttarch_wr_u32(mtex + to, 8u); to += 8u; }
            to += 4u;
            { float f1 = 1.0f, f2 = 2.0f;
              memcpy(mtex + to + 48u, &f1, 4u); memcpy(mtex + to + 52u, &f1, 4u); memcpy(mtex + to + 56u, &f1, 4u);
              memcpy(mtex + to + 64u, &f2, 4u);
            }
            to += 84u;
            ttarch_wr_u32(mtex + to + 4u, 16u); ttarch_wr_u32(mtex + to + 8u, 2u);
            ttarch_wr_u32(mtex + to + 12u, 3u); ttarch_wr_u32(mtex + to + 16u, 2u);
            to += 20u;
            ttarch_wr_u32(mtex + to + 4u, 41u); ttarch_wr_u32(mtex + to + 8u, 9u);
            ttarch_wr_u32(mtex + to + 12u, 3u); ttarch_wr_u32(mtex + to + 16u, 4u);
            to += 20u;
            ttarch_wr_u32(mtex + t_md_off, (uint32_t)(to - t_md_st) + 4u);
            ttarch_wr_u32(mtex + t_def_off, (uint32_t)(to - t_start));
            ttarch_wr_u32(mtex + t_async_off, 18u);
            mtex[to + 2] = 1u; mtex[to + 4] = 2u; to += 6u;
            ttarch_wr_u32(mtex + to + 0u, (2u << 30u));
            ttarch_wr_u32(mtex + to + 4u, 1023u | (2u << 30u));
            ttarch_wr_u32(mtex + to + 8u, 512u | (1023u << 10u) | (2u << 30u));
            to += 12u;

            twd_d3dmesh_t mt;
            TWD_CHECK(twd_d3dmesh_parse_memory(mtex, to, &mt) == 0);
            TWD_CHECK(mt.texture_count == 1u && mt.texture_crcs[0] == 0x123456789abcdef0ULL);
            {
                static const uint8_t k_rgba2x2[16] = {
                    255u, 40u, 40u, 255u,  255u, 40u, 40u, 255u,
                    255u, 40u, 40u, 255u,  255u, 40u, 40u, 255u
                };
                twd_gfx_texture_t *gtex = twd_gfx_texture_create(zgdev, 2u, 2u, 0u);
                TWD_CHECK(gtex != NULL);
                TWD_CHECK(twd_gfx_texture_update(gtex, k_rgba2x2, sizeof(k_rgba2x2)) == 0);
                twd_gfx_clear(zgdev, k_zblk, 1.0f, 0u);
                TWD_CHECK(twd_d3dmesh_draw_camera(zgdev, &mt, gtex, k_cam_p, 0.0f, 0.0f, 55.0f,
                                                  k_obj_p, NULL, NULL) == 0);
                int tex_lit = 0;
                for (size_t pi = 0u; pi < 64u * 64u; ++pi) {
                    if (zbb[pi * 4u + 0u] > 100u && zbb[pi * 4u + 1u] < 60u) tex_lit++;
                }
                TWD_CHECK(tex_lit > 10);
                twd_gfx_texture_destroy(gtex);
            }
            twd_d3dmesh_free(&mt);
            twd_gfx_device_destroy(zgdev);
        }

        twd_crypto_clear_archive_key();
    }

    TWD_CHECK(((uint32_t (*)(void *))(*(void *const **)rd3d)[2])(rd3d) == 0u);
    twd_window_destroy(rwin);

    /* Win32 / CryptoAPI / WinSock2 / Clipboard / Compat Binding PAL checks */
    {
        twd_crypt_ctx_t *cctx = twd_crypt_acquire(0u);
        TWD_CHECK(cctx != NULL);
        twd_crypt_hash_t *sha = twd_crypt_create_hash(cctx, TWD_CALG_SHA256);
        TWD_CHECK(sha != NULL);
        TWD_CHECK(twd_crypt_hash_data(sha, "abc", 3u) == 0);
        uint8_t dig[32];
        size_t dlen = sizeof(dig);
        TWD_CHECK(twd_crypt_get_hash_param(sha, TWD_HP_HASHVAL, dig, &dlen) == 0 && dlen == 32u);
        static const uint8_t k_sha256_abc[32] = {
            0xba,0x78,0x16,0xbf, 0x8f,0x01,0xcf,0xea, 0x41,0x41,0x40,0xde, 0x5d,0xae,0x22,0x23,
            0xb0,0x03,0x61,0xa3, 0x96,0x17,0x7a,0x9c, 0xb4,0x10,0xff,0x61, 0xf2,0x00,0x15,0xad
        };
        TWD_CHECK(memcmp(dig, k_sha256_abc, 32u) == 0);
        twd_crypt_destroy_hash(sha);

        twd_crypt_hash_t *md5 = twd_crypt_create_hash(cctx, TWD_CALG_MD5);
        TWD_CHECK(md5 != NULL && twd_crypt_hash_data(md5, "abc", 3u) == 0);
        dlen = sizeof(dig);
        TWD_CHECK(twd_crypt_get_hash_param(md5, TWD_HP_HASHVAL, dig, &dlen) == 0 && dlen == 16u);
        static const uint8_t k_md5_abc[16] = {
            0x90,0x01,0x50,0x98, 0x3c,0xd2,0x4f,0xb0, 0xd6,0x96,0x3f,0x7d, 0x28,0xe1,0x7f,0x72
        };
        TWD_CHECK(memcmp(dig, k_md5_abc, 16u) == 0);
        twd_crypt_destroy_hash(md5);
        twd_crypt_release(cctx);

        int ptr_sentinel = 42;
        void *enc = twd_encode_pointer(&ptr_sentinel);
        TWD_CHECK(enc != &ptr_sentinel && twd_decode_pointer(enc) == &ptr_sentinel);

        twd_slist_head_t slh;
        twd_slist_entry_t sle1, sle2;
        twd_slist_init(&slh);
        twd_slist_push(&slh, &sle1);
        twd_slist_push(&slh, &sle2);
        TWD_CHECK(slh.depth == 2u && twd_slist_pop(&slh) == &sle2 && twd_slist_pop(&slh) == &sle1 && twd_slist_pop(&slh) == NULL);

        twd_pipe_t *pp = twd_pipe_create();
        TWD_CHECK(pp != NULL && twd_pipe_write(pp, "hello", 5u) == 5u);
        char pbuf[16] = {0};
        size_t pavail = 0u;
        TWD_CHECK(twd_pipe_peek(pp, pbuf, 3u, &pavail) == 3u && pavail == 5u && memcmp(pbuf, "hel", 3u) == 0);
        TWD_CHECK(twd_pipe_read(pp, pbuf, 5u) == 5u && memcmp(pbuf, "hello", 5u) == 0);
        twd_pipe_close(pp);

        twd_systemtime_t stime;
        TWD_CHECK(twd_filetime_to_systemtime(0ULL, &stime) == 0 && stime.year == 1601u && stime.month == 1u && stime.day == 1u);
        const void *ver_ptr = NULL; uint32_t vl = 0u;
        TWD_CHECK(twd_file_version_query("\\", &ver_ptr, &vl) == 0 && ver_ptr != NULL && vl == 52u);

        TWD_CHECK(twd_clipboard_open() == 0 && twd_clipboard_set_text("Clementine") == 0);
        char cbuf[32] = {0};
        TWD_CHECK(twd_clipboard_get_text(cbuf, sizeof(cbuf)) == 10 && strcmp(cbuf, "Clementine") == 0);
        twd_clipboard_close();

        uint8_t ip4[4] = {0}, ip6[16] = {0};
        TWD_CHECK(twd_inet_pton(2, "127.0.0.1", ip4) == 1 && ip4[0] == 127u && ip4[3] == 1u);
        TWD_CHECK(twd_inet_pton(2, "999.0.0.1", ip4) == 0);
        TWD_CHECK(twd_inet_pton(23, "2001:db8::1", ip6) == 1 && ip6[0] == 0x20u && ip6[1] == 0x01u && ip6[15] == 1u);
        TWD_CHECK(twd_ntohl(0x11223344u) == 0x44332211u);

        TWD_CHECK(twd_import_binding_count() == 117u);
        TWD_CHECK(twd_import_lookup("ADVAPI32.dll", "CryptAcquireContextW") != NULL);
        TWD_CHECK(twd_import_lookup("WS2_32.dll", "inet_pton") != NULL);
        TWD_CHECK(twd_import_lookup("KERNEL32.dll", "RtlCaptureContext") != NULL);
    }

    /* Multi-material batch texture camera draw check */
    {
        twd_gfx_desc_t mdesc;
        memset(&mdesc, 0, sizeof(mdesc));
        mdesc.width = 64u; mdesc.height = 64u; mdesc.preferred_backend = TWD_GFX_BACKEND_NONE;
        twd_gfx_device_t *mg = twd_gfx_device_create(&mdesc);
        TWD_CHECK(mg != NULL);

        static const float k_verts[6 * 5] = {
            /* Batch 0 (left tri -> red tex): x, y, z, u, v */
            -1.2f, 3.8f, 0.0f, 0.5f, 0.5f,
            -0.2f, 3.8f, 0.0f, 0.5f, 0.5f,
            -0.7f, 4.8f, 0.0f, 0.5f, 0.5f,
            /* Batch 1 (right tri -> blue tex): */
             0.2f, 3.8f, 0.0f, 0.5f, 0.5f,
             1.2f, 3.8f, 0.0f, 0.5f, 0.5f,
             0.7f, 4.8f, 0.0f, 0.5f, 0.5f
        };
        static const uint16_t k_inds[6] = {0u, 1u, 2u, 3u, 4u, 5u};
        twd_d3dmesh_batch_t batches[2];
        memset(batches, 0, sizeof(batches));
        batches[0].start_index = 0u; batches[0].num_indices = 3u; batches[0].material_index = 0;
        batches[1].start_index = 3u; batches[1].num_indices = 3u; batches[1].material_index = 1;

        twd_d3dmesh_t mm;
        memset(&mm, 0, sizeof(mm));
        mm.vertex_count = 6u; mm.vertex_stride = 20u;
        mm.vertex_data = (uint8_t *)malloc(sizeof(k_verts));
        mm.vertex_bytes = sizeof(k_verts);
        memcpy(mm.vertex_data, k_verts, sizeof(k_verts));
        mm.index_count = 6u; mm.index_stride = 2u;
        mm.index_data = (uint8_t *)malloc(sizeof(k_inds));
        mm.index_bytes = sizeof(k_inds);
        memcpy(mm.index_data, k_inds, sizeof(k_inds));
        mm.batch_count = 2u;
        mm.batches = (twd_d3dmesh_batch_t *)malloc(sizeof(batches));
        memcpy(mm.batches, batches, sizeof(batches));

        static const uint8_t k_red[16] = {255u,20u,20u,255u, 255u,20u,20u,255u, 255u,20u,20u,255u, 255u,20u,20u,255u};
        static const uint8_t k_blu[16] = {20u,20u,255u,255u, 20u,20u,255u,255u, 20u,20u,255u,255u, 20u,20u,255u,255u};
        twd_gfx_texture_t *tarr[2];
        tarr[0] = twd_gfx_texture_create(mg, 2u, 2u, 0u);
        tarr[1] = twd_gfx_texture_create(mg, 2u, 2u, 0u);
        TWD_CHECK(tarr[0] != NULL && tarr[1] != NULL);
        TWD_CHECK(twd_gfx_texture_update(tarr[0], k_red, sizeof(k_red)) == 0);
        TWD_CHECK(twd_gfx_texture_update(tarr[1], k_blu, sizeof(k_blu)) == 0);

        static const float k_blk[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        static const float k_cp[3] = {0.0f, 4.3f, 4.0f};
        twd_gfx_clear(mg, k_blk, 1.0f, 0u);
        TWD_CHECK(twd_d3dmesh_draw_camera_multi(
            mg, &mm, (const twd_gfx_texture_t *const *)tarr, 2u, k_cp, 0.0f, 0.0f, 55.0f, NULL, NULL, NULL) == 0);
        size_t mbsz = 0u;
        const uint8_t *mbb = twd_gfx_backbuffer_data(mg, NULL, NULL, &mbsz);
        int red_px = 0, blu_px = 0;
        for (size_t pi = 0u; pi < 64u * 64u; ++pi) {
            if (mbb[pi * 4u + 0u] > 120u && mbb[pi * 4u + 2u] < 40u) red_px++;
            if (mbb[pi * 4u + 2u] > 120u && mbb[pi * 4u + 0u] < 40u) blu_px++;
        }
        TWD_CHECK(red_px > 5 && blu_px > 5);
        twd_gfx_texture_destroy(tarr[0]);
        twd_gfx_texture_destroy(tarr[1]);
        twd_d3dmesh_free(&mm);
        twd_gfx_device_destroy(mg);
    }

    /* Hardware GL/GLES3 triangle batching, shader/VBO upload, Z-test & present overlay test */
    {
        memset(&s_mgl, 0, sizeof(s_mgl));
        s_mgl.next_id = 1u;

        twd_gfx_desc_t hdesc;
        memset(&hdesc, 0, sizeof(hdesc));
        hdesc.width = 64u;
        hdesc.height = 64u;
        hdesc.preferred_backend = TWD_GFX_BACKEND_NONE;
        twd_gfx_device_t *hw = twd_gfx_device_create(&hdesc);
        TWD_CHECK(hw != NULL);

        twd_gfx_gl_procs_t mprocs;
        memset(&mprocs, 0, sizeof(mprocs));
        mprocs.glViewport = mgl_viewport;
        mprocs.glClearColor = mgl_clear_color;
        mprocs.glClear = mgl_clear;
        mprocs.glDrawArrays = mgl_draw_arrays;
        mprocs.glGenBuffers = mgl_gen_buffers;
        mprocs.glDeleteBuffers = mgl_del_buffers;
        mprocs.glBindBuffer = mgl_bind_buffer;
        mprocs.glBufferData = mgl_buffer_data;
        mprocs.glBufferSubData = mgl_buffer_sub_data;
        mprocs.glGenTextures = mgl_gen_textures;
        mprocs.glDeleteTextures = mgl_del_textures;
        mprocs.glActiveTexture = mgl_active_texture;
        mprocs.glBindTexture = mgl_bind_texture;
        mprocs.glTexImage2D = mgl_tex_image_2d;
        mprocs.glTexSubImage2D = mgl_tex_sub_image_2d;
        mprocs.glTexParameteri = mgl_tex_param;
        mprocs.glCreateShader = mgl_create_shader;
        mprocs.glShaderSource = mgl_shader_src;
        mprocs.glCompileShader = mgl_compile_shader;
        mprocs.glDeleteShader = mgl_delete_shader;
        mprocs.glGetShaderiv = mgl_get_shader_iv;
        mprocs.glCreateProgram = mgl_create_program;
        mprocs.glAttachShader = mgl_attach_shader;
        mprocs.glLinkProgram = mgl_link_program;
        mprocs.glUseProgram = mgl_use_program;
        mprocs.glDeleteProgram = mgl_delete_program;
        mprocs.glGetProgramiv = mgl_get_program_iv;
        mprocs.glGetAttribLocation = mgl_get_attrib;
        mprocs.glGetUniformLocation = mgl_get_unif;
        mprocs.glEnableVertexAttribArray = mgl_enable_vaa;
        mprocs.glDisableVertexAttribArray = mgl_disable_vaa;
        mprocs.glVertexAttribPointer = mgl_vap;
        mprocs.glUniform1i = mgl_u1i;
        mprocs.glUniform1f = mgl_u1f;
        mprocs.glUniform2f = mgl_u2f;
        mprocs.glUniform4f = mgl_u4f;
        mprocs.glEnable = mgl_enable;
        mprocs.glDisable = mgl_disable;
        mprocs.glDepthFunc = mgl_depth_func;
        mprocs.glDepthMask = mgl_depth_mask;
        mprocs.glBlendFunc = mgl_blend_func;
        mprocs.glGenVertexArrays = mgl_gen_vaos;
        mprocs.glDeleteVertexArrays = mgl_del_vaos;
        mprocs.glBindVertexArray = mgl_bind_vao;
        mprocs.swap_buffers = mgl_swap;

        TWD_CHECK(twd_gfx_attach_gl_procs(hw, &mprocs, &s_mgl, 1) == 0);
        TWD_CHECK(twd_gfx_has_gl_dispatch(hw) == 2);
        char hdrv[32];
        TWD_CHECK(twd_gfx_probe_driver(hw, hdrv, sizeof(hdrv)) == TWD_GFX_BACKEND_GLES3);

        static const float k_hw_bg[4] = {0.1f, 0.2f, 0.3f, 1.0f};
        twd_gfx_clear(hw, k_hw_bg, 1.0f, 0u);
        TWD_CHECK(s_mgl.clear_calls == 1u && (s_mgl.last_clear_mask & 0x4100u) == 0x4100u);

        static const uint8_t k_hw_tex_px[16] = {
            255u,255u,255u,255u, 255u,255u,255u,255u,
            255u,255u,255u,255u, 255u,255u,255u,255u
        };
        twd_gfx_texture_t *hw_tex = twd_gfx_texture_create(hw, 2u, 2u, 0u);
        TWD_CHECK(hw_tex != NULL);
        TWD_CHECK(twd_gfx_texture_update(hw_tex, k_hw_tex_px, sizeof(k_hw_tex_px)) == 0);

        static const uint8_t k_rect_rgba[4] = {20u, 30u, 40u, 200u};
        static const uint8_t k_alpha_mask[4] = {255u, 255u, 255u, 255u};
        TWD_CHECK(twd_gfx_draw_sprite(hw, hw_tex, 0, 0, 2, 2, 0, 0, 64, 64, NULL) == 0);
        twd_gfx_vertex2d_t hw_t1[3] = {
            {8.0f, 8.0f, 1.5f, 0.0f, 0.0f, {255u, 0u, 0u, 255u}},
            {48.0f, 8.0f, 1.5f, 1.0f, 0.0f, {0u, 255u, 0u, 255u}},
            {28.0f, 48.0f, 1.5f, 0.5f, 1.0f, {0u, 0u, 255u, 255u}}
        };
        twd_gfx_vertex2d_t hw_t2[3] = {
            {10.0f, 10.0f, 3.0f, 0.0f, 0.0f, {200u, 200u, 200u, 255u}},
            {40.0f, 10.0f, 3.0f, 1.0f, 0.0f, {200u, 200u, 200u, 255u}},
            {25.0f, 40.0f, 3.0f, 0.5f, 1.0f, {200u, 200u, 200u, 255u}}
        };
        TWD_CHECK(twd_gfx_draw_triangle_z(hw, hw_tex, hw_t1) == 0);
        TWD_CHECK(twd_gfx_draw_triangle_z(hw, hw_tex, hw_t2) == 0);
        TWD_CHECK(twd_gfx_draw_rect(hw, 4, 4, 16, 8, k_rect_rgba) == 0);
        TWD_CHECK(twd_gfx_draw_alpha8(hw, k_alpha_mask, 2, 2, 12, 12, k_rect_rgba) == 0);

        twd_gfx_hw_stats_t hws_pre;
        twd_gfx_get_hw_stats(hw, &hws_pre);
        /* sprite (6) + 2 coalesced Z triangles (6) + rect (6) = 18 queued verts across 3 batches */
        TWD_CHECK(hws_pre.hw_active == 1 && hws_pre.pending_tri_verts == 18u);
        TWD_CHECK(hws_pre.pending_tri_batches == 3u && hws_pre.backbuffer_dirty == 1);

        TWD_CHECK(twd_gfx_present(hw, 1u) == 0);

        twd_gfx_hw_stats_t hws_post;
        twd_gfx_get_hw_stats(hw, &hws_post);
        TWD_CHECK(hws_post.hw_tri_flushes == 1ULL && hws_post.hw_tri_verts == 18ULL);
        TWD_CHECK(hws_post.hw_overlay_blits == 1ULL && hws_post.backbuffer_dirty == 0);
        TWD_CHECK(hws_post.pending_tri_verts == 0u && hws_post.tri_program != 0u && hws_post.tri_vbo != 0u);
        TWD_CHECK(s_mgl.shader_compiles == 2u && s_mgl.program_links == 1u);
        TWD_CHECK(s_mgl.draw_arrays_calls == 4u && s_mgl.draw_arrays_verts_total == 24u);
        TWD_CHECK(s_mgl.saw_depth_enabled_draws == 1u && s_mgl.saw_depth_disabled_draws == 3u);
        TWD_CHECK(s_mgl.saw_tex_enabled_draws == 3u && s_mgl.saw_tex_disabled_draws == 1u);
        TWD_CHECK(s_mgl.swap_calls == 1u);

        twd_gfx_texture_destroy(hw_tex);
        twd_gfx_device_destroy(hw);
        TWD_CHECK(s_mgl.active_buffers == 0 && s_mgl.active_textures == 0 &&
                  s_mgl.active_programs == 0 && s_mgl.active_vaos == 0);
    }

    /* Skeletal .skl FK, .anm CSPK2 decode, .chore clip sampling & skinned .d3dmesh draw */
    {
        uint64_t crc_pelvis = twd_crc64(0ULL, "pelvis");
        uint64_t crc_hand = twd_crc64(0ULL, "hand_r");
        uint8_t skl_buf[512];
        memset(skl_buf, 0, sizeof(skl_buf));
        size_t so = 0u;
        memcpy(skl_buf + so, "6VSM", 4u); so += 4u;
        size_t s_def_off = so; so += 4u;
        so += 8u; /* dbg + async */
        ttarch_wr_u32(skl_buf + so, 0u); so += 4u;
        size_t s_start = so;
        ttarch_wr_u32(skl_buf + so, 200u); so += 4u;
        ttarch_wr_u32(skl_buf + so, 2u); so += 4u; /* bone_count = 2 */
        float fone = 1.0f, fy0 = 1.0f, fy1 = 0.5f;
        /* Bone 0: pelvis */
        ttarch_wr_u64(skl_buf + so, crc_pelvis); so += 8u;
        ttarch_wr_u64(skl_buf + so, 0ULL); so += 8u;
        ttarch_wr_u32(skl_buf + so, 0xffffffffu); so += 4u;
        ttarch_wr_u64(skl_buf + so, 0ULL); so += 8u;
        ttarch_wr_u32(skl_buf + so, 0xffffffffu); so += 4u;
        memcpy(skl_buf + so + 4u, &fy0, 4u); so += 12u; /* local_pos=(0,1,0) */
        memcpy(skl_buf + so + 12u, &fone, 4u); so += 16u; /* local_quat=(0,0,0,1) */
        ttarch_wr_u32(skl_buf + so, 32u); so += 4u; /* rx_blk */
        memcpy(skl_buf + so + 12u, &fone, 4u); so += 28u; /* rest_rot + rest_pos */
        for (int k = 0; k < 9; ++k) { memcpy(skl_buf + so, &fone, 4u); so += 4u; }
        ttarch_wr_u32(skl_buf + so, 4u); so += 4u;
        ttarch_wr_u32(skl_buf + so, 4u); so += 4u;
        ttarch_wr_u32(skl_buf + so, 0u); so += 4u;
        /* Bone 1: hand_r parented to bone 0 */
        ttarch_wr_u64(skl_buf + so, crc_hand); so += 8u;
        ttarch_wr_u64(skl_buf + so, crc_pelvis); so += 8u;
        ttarch_wr_u32(skl_buf + so, 0u); so += 4u;
        ttarch_wr_u64(skl_buf + so, 0ULL); so += 8u;
        ttarch_wr_u32(skl_buf + so, 0xffffffffu); so += 4u;
        memcpy(skl_buf + so + 4u, &fy1, 4u); so += 12u; /* local_pos=(0,0.5,0) */
        memcpy(skl_buf + so + 12u, &fone, 4u); so += 16u; /* local_quat=(0,0,0,1) */
        ttarch_wr_u32(skl_buf + so, 32u); so += 4u;
        memcpy(skl_buf + so + 12u, &fone, 4u); so += 28u;
        for (int k = 0; k < 9; ++k) { memcpy(skl_buf + so, &fone, 4u); so += 4u; }
        ttarch_wr_u32(skl_buf + so, 4u); so += 4u;
        ttarch_wr_u32(skl_buf + so, 4u); so += 4u;
        ttarch_wr_u32(skl_buf + so, 0u); so += 4u;
        ttarch_wr_u32(skl_buf + s_def_off, (uint32_t)(so - s_start));

        twd_skeleton_t skl;
        TWD_CHECK(twd_skeleton_parse_memory(skl_buf, so, &skl) == 0);
        TWD_CHECK(skl.bone_count == 2u);
        TWD_CHECK(twd_skeleton_find_bone(&skl, crc_hand) == 1);
        TWD_CHECK(fabsf(skl.inv_bind_mats[16 + 7] - (-1.5f)) < 1e-4f);

        twd_pose_bone_t poses[2];
        float bworld[32];
        twd_skeleton_init_rest_pose(&skl, poses);
        poses[0].quat[0] = 0.0f; poses[0].quat[1] = 0.0f;
        poses[0].quat[2] = 0.70710678f; poses[0].quat[3] = 0.70710678f;
        twd_skeleton_eval_fk(&skl, poses, bworld);
        TWD_CHECK(fabsf(bworld[16 + 3] - (-0.5f)) < 1e-4f);
        TWD_CHECK(fabsf(bworld[16 + 7] - 1.0f) < 1e-4f);

        /* Synthetic MSV6 .anm with CSPK2: 1 full quat pack (drop=0 -> +90 deg Y rot) */
        uint8_t anm_buf[512];
        memset(anm_buf, 0, sizeof(anm_buf));
        size_t ao = 0u;
        memcpy(anm_buf + ao, "6VSM", 4u); ao += 4u;
        size_t a_def_off = ao; ao += 4u;
        ao += 8u;
        ttarch_wr_u32(anm_buf + ao, 0u); ao += 4u;
        size_t a_start = ao;
        uint64_t anm_crc = twd_crc64(0ULL, "test_rot_y.anm");
        ttarch_wr_u32(anm_buf + ao + 0x00u, 5u);
        ttarch_wr_u64(anm_buf + ao + 0x08u, anm_crc);
        memcpy(anm_buf + ao + 0x10u, &fone, 4u); /* length = 1.0 */
        ttarch_wr_u32(anm_buf + ao + 0x1du, 1u); /* val_cnt = 1 */
        ao += 0x21u;
        ttarch_wr_u32(anm_buf + ao + 4u, 2u); /* tag = 2 */
        ttarch_wr_u64(anm_buf + ao + 20u, 0x5d3e9fc6fa9369bfULL);
        size_t sub_off = ao + 32u;
        ao += 0x24u;
        size_t p_start = ao;
        memcpy(anm_buf + ao + 0x48u, &fone, 4u); /* time_scale = 1.0 */
        ttarch_wr_u32(anm_buf + ao + 0x4cu, 1u); /* bone_count = 1 */
        ttarch_wr_u32(anm_buf + ao + 0x50u, 32u); /* sample_bytes = 32 */
        ao += 0x60u;
        /* Full quat sample: ix=524288 (0), iy=4194303 (+1/sqrt2), iz=2097152 (0) */
        uint32_t ix = 524288u, iy = 4194303u, iz = 2097152u;
        uint32_t w0 = (ix & 0x3ffu) | ((iy & 0x7ffu) << 10u) | ((iz & 0x7ffu) << 21u);
        uint32_t w1 = ((ix >> 10u) & 0x3ffu) | (((iy >> 11u) & 0x7ffu) << 10u) | (((iz >> 11u) & 0x7ffu) << 21u);
        for (int s = 0; s < 4; ++s) {
            ttarch_wr_u32(anm_buf + ao + (size_t)s * 4u, w0);
            ttarch_wr_u32(anm_buf + ao + 16u + (size_t)s * 4u, w1);
        }
        ao += 32u;
        ttarch_wr_u64(anm_buf + ao, crc_pelvis); ao += 8u;
        ttarch_wr_u32(anm_buf + ao, (0x4000u << 16u) | 0u); ao += 4u;
        ttarch_wr_u32(anm_buf + ao, (0x4000u << 16u) | 65535u); ao += 4u;
        ttarch_wr_u32(anm_buf + sub_off, (uint32_t)(ao - p_start));
        ttarch_wr_u32(anm_buf + a_def_off, (uint32_t)(ao - a_start));

        twd_anm_t anm;
        TWD_CHECK(twd_anm_parse_memory(anm_buf, ao, &anm) == 0);
        TWD_CHECK(anm.has_cspk2 == 1 && anm.cspk2.bone_count == 1u);
        twd_skeleton_init_rest_pose(&skl, poses);
        twd_anm_eval_skeleton_pose(&anm, &skl, 0.5f, 1.0f, 0, poses);
        TWD_CHECK(fabsf(poses[0].quat[1] - 0.70710678f) < 0.01f);
        TWD_CHECK(fabsf(poses[0].quat[3] - 0.70710678f) < 0.01f);

        /* Synthetic .chore clip extraction + twd_chore_sample_agent_clips */
        uint8_t ch_buf[256];
        memset(ch_buf, 0, sizeof(ch_buf));
        size_t co = 0u;
        memcpy(ch_buf + co, "6VSM", 4u); co += 4u;
        size_t c_def_off = co; co += 4u;
        co += 8u;
        ttarch_wr_u32(ch_buf + co, 0u); co += 4u;
        size_t c_start = co;
        ttarch_wr_u32(ch_buf + co, 18u); co += 4u;
        ttarch_wr_u32(ch_buf + co, 10u); co += 4u;
        memcpy(ch_buf + co, "test.chore", 10u); co += 10u;
        float ch_len = 5.0f, r_len = 2.0f, b_st = 1.0f, b_en = 5.0f;
        co += 4u;
        memcpy(ch_buf + co, &ch_len, 4u); co += 4u;
        ttarch_wr_u32(ch_buf + co, 1u); co += 4u;
        ttarch_wr_u32(ch_buf + co, 1u); co += 4u;
        /* ChoreResource[0] */
        ttarch_wr_u32(ch_buf + co + 0u, 2u);
        ttarch_wr_u64(ch_buf + co + 4u, anm_crc);
        memcpy(ch_buf + co + 12u, &r_len, 4u);
        ttarch_wr_u32(ch_buf + co + 16u, 10u);
        ttarch_wr_u32(ch_buf + co + 24u, 8u);
        ttarch_wr_u32(ch_buf + co + 32u, 0x14u);
        ttarch_wr_u64(ch_buf + co + 36u, anm_crc);
        ttarch_wr_u64(ch_buf + co + 44u, 0x774cfa08ca715d06ULL);
        co += 52u;
        ttarch_wr_u32(ch_buf + co + 0u, 21u);
        ttarch_wr_u32(ch_buf + co + 4u, 1u);
        memcpy(ch_buf + co + 8u, &b_st, 4u);
        memcpy(ch_buf + co + 12u, &b_en, 4u);
        co += 16u;
        /* ChoreAgent "Clementine" linking res_idx = 0 */
        ttarch_wr_u32(ch_buf + co + 0u, 18u);
        ttarch_wr_u32(ch_buf + co + 4u, 10u);
        memcpy(ch_buf + co + 8u, "Clementine", 10u);
        ttarch_wr_u32(ch_buf + co + 22u, 12u);
        ttarch_wr_u32(ch_buf + co + 26u, 1u);
        ttarch_wr_u32(ch_buf + co + 30u, 0u);
        co += 34u;
        ttarch_wr_u32(ch_buf + c_def_off, (uint32_t)(co - c_start));

        twd_chore_t ch_s;
        TWD_CHECK(twd_chore_parse_memory(ch_buf, co, &ch_s) == 0);
        TWD_CHECK(ch_s.clip_count == 1u && ch_s.clips[0].res_crc == anm_crc && ch_s.clips[0].loop == 1);
        twd_chore_active_clip_t act[4];
        TWD_CHECK(twd_chore_sample_agent_clips(&ch_s, "Clementine", 0.5f, act, 4u) == 0u);
        TWD_CHECK(twd_chore_sample_agent_clips(&ch_s, "Clementine", 4.5f, act, 4u) == 1u);
        TWD_CHECK(fabsf(act[0].local_time_sec - 1.5f) < 1e-4f);

        /* Skinned .d3dmesh + palette + twd_d3dmesh_draw_camera_skinned */
        uint8_t smb[768];
        memset(smb, 0, sizeof(smb));
        size_t mo = 0u;
        memcpy(smb + mo, "6VSM", 4u); mo += 4u;
        size_t m_def_off = mo; mo += 4u;
        mo += 4u;
        size_t m_async_off = mo; mo += 4u;
        ttarch_wr_u32(smb + mo, 0u); mo += 4u;
        size_t m_start = mo;
        ttarch_wr_u32(smb + mo, 12u); ttarch_wr_u32(smb + mo + 4u, 4u);
        memcpy(smb + mo + 8u, "skin", 4u); mo += 12u;
        ttarch_wr_u32(smb + mo, 55u); mo += 4u;
        mo += 1u; /* mbHasProps */
        { memcpy(smb + mo, &fone, 4u); } mo += 4u; /* lightmapScale */
        mo += 4u + 8u + 4u + 1u; /* uv_ver + lod_crc + dep_cnt + has_cp */
        size_t m_md_off = mo; mo += 4u;
        size_t m_md_st = mo;
        size_t m_lod_off = mo; mo += 4u;
        size_t m_lod_st = mo;
        ttarch_wr_u32(smb + mo, 1u); mo += 4u; /* lod_count */
        ttarch_wr_u32(smb + mo, 8u); mo += 8u; /* mBatches[0] empty */
        ttarch_wr_u32(smb + mo, 8u); mo += 8u; /* mBatches[1] empty */
        mo += 4u + 24u + 16u + 4u;
        memcpy(smb + mo + 0u, &fone, 4u);
        memcpy(smb + mo + 4u, &fone, 4u);
        memcpy(smb + mo + 8u, &fone, 4u);
        mo += 12u + 12u + 12u + 8u;
        ttarch_wr_u32(smb + mo, 3u); mo += 8u; /* vertex_count + flags */
        ttarch_wr_u32(smb + m_lod_off, (uint32_t)(mo - m_lod_st) + 4u);
        for (int ci = 0; ci < 6; ++ci) {
            if (ci == 3) {
                ttarch_wr_u32(smb + mo, 4u + 4u + 56u);
                ttarch_wr_u32(smb + mo + 4u, 1u);
                ttarch_wr_u64(smb + mo + 8u, crc_pelvis);
                mo += 4u + 4u + 56u;
            } else {
                ttarch_wr_u32(smb + mo, 8u);
                mo += 8u;
            }
        }
        mo += 4u; /* mVertexStreams */
        /* 4 buffers: ib(6B), pos fmt=0/usage=41 stride=12(36B), bw fmt=41(12B), bi fmt=32(12B) = 66B */
        ttarch_wr_u32(smb + mo + 4u, 16u); ttarch_wr_u32(smb + mo + 8u, 2u);
        ttarch_wr_u32(smb + mo + 12u, 3u); ttarch_wr_u32(smb + mo + 16u, 2u); mo += 20u;
        ttarch_wr_u32(smb + mo + 4u, 0u); ttarch_wr_u32(smb + mo + 8u, 41u);
        ttarch_wr_u32(smb + mo + 12u, 3u); ttarch_wr_u32(smb + mo + 16u, 12u); mo += 20u;
        ttarch_wr_u32(smb + mo + 4u, 41u); ttarch_wr_u32(smb + mo + 8u, 9u);
        ttarch_wr_u32(smb + mo + 12u, 3u); ttarch_wr_u32(smb + mo + 16u, 4u); mo += 20u;
        ttarch_wr_u32(smb + mo + 4u, 32u); ttarch_wr_u32(smb + mo + 8u, 9u);
        ttarch_wr_u32(smb + mo + 12u, 3u); ttarch_wr_u32(smb + mo + 16u, 4u); mo += 20u;
        ttarch_wr_u32(smb + m_md_off, (uint32_t)(mo - m_md_st) + 4u);
        ttarch_wr_u32(smb + m_def_off, (uint32_t)(mo - m_start));
        ttarch_wr_u32(smb + m_async_off, 66u);
        /* ib */
        smb[mo + 2u] = 1u; smb[mo + 4u] = 2u; mo += 6u;
        /* pos: tri at (-0.6, 0.0, 0), (0.6, 0.0, 0), (0, 0.8, 0) (below cam y=3.0 view until +2m pelvis move) */
        float tri_p[9] = {-0.6f, 0.0f, 0.0f,  0.6f, 0.0f, 0.0f,  0.0f, 0.8f, 0.0f};
        memcpy(smb + mo, tri_p, sizeof(tri_p)); mo += 36u;
        /* bw: 0 -> w0 = 1.0 */
        mo += 12u;
        /* bi: 0 -> bone 0 */
        mo += 12u;

        twd_d3dmesh_t smesh;
        TWD_CHECK(twd_d3dmesh_parse_memory(smb, mo, &smesh) == 0);
        TWD_CHECK(smesh.bone_count == 1u && smesh.blend_indices != NULL && smesh.blend_weights != NULL);

        twd_gfx_desc_t skg_desc;
        memset(&skg_desc, 0, sizeof(skg_desc));
        skg_desc.width = 64u; skg_desc.height = 64u;
        twd_gfx_device_t *skdev = twd_gfx_device_create(&skg_desc);
        TWD_CHECK(skdev != NULL);
        const uint8_t *skbb = twd_gfx_backbuffer_data(skdev, NULL, NULL, NULL);
        TWD_CHECK(skbb != NULL);

        /* Posed skeleton moves pelvis up by +2.0m (from y=1.0 to y=3.0) */
        twd_skeleton_init_rest_pose(&skl, poses);
        poses[0].pos[1] = 3.0f;
        twd_skeleton_eval_fk(&skl, poses, bworld);
        float pal[16];
        twd_d3dmesh_build_skin_palette(&smesh, &skl, bworld, pal);

        static const float k_skcam[3] = {0.0f, 3.0f, 3.5f};
        static const float k_skobj[3] = {0.0f, 0.0f, 0.0f};
        static const uint8_t k_sktint[4] = {240u, 120u, 90u, 255u};
        static const float k_skblk[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        twd_gfx_clear(skdev, k_skblk, 1.0f, 0u);
        TWD_CHECK(twd_d3dmesh_draw_camera_skinned(
            skdev, &smesh, NULL, 0u, k_skcam, 0.0f, 0.0f, 55.0f,
            k_skobj, NULL, NULL, NULL, 0u, k_sktint) == 0);
        int bind_lit = 0;
        for (size_t pi = 0u; pi < 64u * 64u; ++pi) if (skbb[pi * 4u + 0u] > 80u) bind_lit++;

        twd_gfx_clear(skdev, k_skblk, 1.0f, 0u);
        TWD_CHECK(twd_d3dmesh_draw_camera_skinned(
            skdev, &smesh, NULL, 0u, k_skcam, 0.0f, 0.0f, 55.0f,
            k_skobj, NULL, NULL, pal, 1u, k_sktint) == 0);
        int skin_lit = 0;
        for (size_t pi = 0u; pi < 64u * 64u; ++pi) if (skbb[pi * 4u + 0u] > 80u) skin_lit++;
        TWD_CHECK(bind_lit == 0 && skin_lit > 20);

        twd_gfx_device_destroy(skdev);
        twd_d3dmesh_free(&smesh);
        twd_chore_free(&ch_s);
        twd_anm_free(&anm);
        twd_skeleton_free(&skl);
    }

    /* Vertex-normal lighting & GPU hardware 3D skinned batch pipeline tests */
    {
        uint8_t nv_vb[6u * 20u];
        uint16_t nv_ib[6] = {0u, 1u, 2u, 3u, 4u, 5u};
        static const float k_coords[6][3] = {
            {-1.5f, -0.8f, 0.0f}, {-0.3f, -0.8f, 0.0f}, {-0.9f, 0.8f, 0.0f},
            { 0.3f, -0.8f, 0.0f}, { 1.5f, -0.8f, 0.0f}, { 0.9f, 0.8f, 0.0f}
        };
        int8_t nv_norms[6 * 4];
        uint8_t nv_bi[6 * 4];
        uint32_t nv_bw[6];
        for (int vi = 0; vi < 6; ++vi) {
            size_t vo = (size_t)vi * 20u;
            uint32_t bits = 0u;
            for (int k = 0; k < 3; ++k) {
                memcpy(&bits, &k_coords[vi][k], sizeof(bits));
                ttarch_wr_u32(nv_vb + vo + (size_t)k * 4u, bits);
            }
            float uv_half = 0.5f;
            memcpy(&bits, &uv_half, sizeof(bits));
            ttarch_wr_u32(nv_vb + vo + 12u, bits);
            ttarch_wr_u32(nv_vb + vo + 16u, bits);
            int sgn = (vi < 3) ? 1 : -1;
            nv_norms[vi * 4 + 0] = (int8_t)(sgn * 57);
            nv_norms[vi * 4 + 1] = (int8_t)(sgn * 91);
            nv_norms[vi * 4 + 2] = (int8_t)(sgn * 67);
            nv_norms[vi * 4 + 3] = 0;
            nv_bi[vi * 4 + 0] = 0u;
            nv_bi[vi * 4 + 1] = 0u;
            nv_bi[vi * 4 + 2] = 0u;
            nv_bi[vi * 4 + 3] = 0u;
            nv_bw[vi] = 0u;
        }
        twd_d3dmesh_t nmesh;
        memset(&nmesh, 0, sizeof(nmesh));
        nmesh.vertex_data = nv_vb;
        nmesh.vertex_bytes = sizeof(nv_vb);
        nmesh.vertex_stride = 20u;
        nmesh.vertex_count = 6u;
        nmesh.index_data = (uint8_t *)nv_ib;
        nmesh.index_bytes = sizeof(nv_ib);
        nmesh.index_count = 6u;
        nmesh.index_stride = 2u;
        nmesh.normals = nv_norms;
        nmesh.blend_indices = nv_bi;
        nmesh.blend_weights = nv_bw;
        nmesh.bone_count = 1u;

        /* 1. Software fallback smooth vertex-normal shading */
        twd_gfx_desc_t swd;
        memset(&swd, 0, sizeof(swd));
        swd.width = 64u; swd.height = 64u; swd.preferred_backend = TWD_GFX_BACKEND_NONE;
        twd_gfx_device_t *sw_g = twd_gfx_device_create(&swd);
        TWD_CHECK(sw_g != NULL);
        static const float k_ncam[3] = {0.0f, 0.0f, 3.0f};
        static const float k_nblk[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        static const uint8_t k_nwht[4] = {255u, 255u, 255u, 255u};
        twd_gfx_clear(sw_g, k_nblk, 1.0f, 0u);
        TWD_CHECK(twd_d3dmesh_draw_camera_gpu(
            sw_g, &nmesh, NULL, NULL, 0u, k_ncam, 0.0f, 0.0f, 55.0f,
            NULL, NULL, NULL, NULL, 0u, k_nwht) == 0);
        const uint8_t *nbb = twd_gfx_backbuffer_data(sw_g, NULL, NULL, NULL);
        TWD_CHECK(nbb != NULL);
        const uint8_t *px_lit = nbb + ((size_t)32u * 64u + 19u) * 4u;
        const uint8_t *px_drk = nbb + ((size_t)32u * 64u + 45u) * 4u;
        TWD_CHECK(px_lit[0] > 200u && px_drk[0] > 40u && px_drk[0] < 100u &&
                  (uint32_t)px_lit[0] > (uint32_t)px_drk[0] * 2u);
        twd_gfx_device_destroy(sw_g);

        /* 2. Mock GLES3 hardware 3D VBO/IBO, bone palette texture upload & glDrawElements */
        memset(&s_mgl, 0, sizeof(s_mgl));
        s_mgl.next_id = 1u;
        twd_gfx_desc_t hw3d_desc;
        memset(&hw3d_desc, 0, sizeof(hw3d_desc));
        hw3d_desc.width = 64u; hw3d_desc.height = 64u; hw3d_desc.preferred_backend = TWD_GFX_BACKEND_NONE;
        twd_gfx_device_t *hw3d = twd_gfx_device_create(&hw3d_desc);
        TWD_CHECK(hw3d != NULL);

        twd_gfx_gl_procs_t m3d;
        memset(&m3d, 0, sizeof(m3d));
        m3d.glViewport = mgl_viewport;
        m3d.glClearColor = mgl_clear_color;
        m3d.glClear = mgl_clear;
        m3d.glDrawArrays = mgl_draw_arrays;
        m3d.glDrawElements = mgl_draw_elements;
        m3d.glGenBuffers = mgl_gen_buffers;
        m3d.glDeleteBuffers = mgl_del_buffers;
        m3d.glBindBuffer = mgl_bind_buffer;
        m3d.glBufferData = mgl_buffer_data;
        m3d.glBufferSubData = mgl_buffer_sub_data;
        m3d.glGenTextures = mgl_gen_textures;
        m3d.glDeleteTextures = mgl_del_textures;
        m3d.glActiveTexture = mgl_active_texture;
        m3d.glBindTexture = mgl_bind_texture;
        m3d.glTexImage2D = mgl_tex_image_2d;
        m3d.glTexSubImage2D = mgl_tex_sub_image_2d;
        m3d.glTexParameteri = mgl_tex_param;
        m3d.glCreateShader = mgl_create_shader;
        m3d.glShaderSource = mgl_shader_src;
        m3d.glCompileShader = mgl_compile_shader;
        m3d.glDeleteShader = mgl_delete_shader;
        m3d.glGetShaderiv = mgl_get_shader_iv;
        m3d.glCreateProgram = mgl_create_program;
        m3d.glAttachShader = mgl_attach_shader;
        m3d.glLinkProgram = mgl_link_program;
        m3d.glUseProgram = mgl_use_program;
        m3d.glDeleteProgram = mgl_delete_program;
        m3d.glGetProgramiv = mgl_get_program_iv;
        m3d.glGetAttribLocation = mgl_get_attrib;
        m3d.glGetUniformLocation = mgl_get_unif;
        m3d.glEnableVertexAttribArray = mgl_enable_vaa;
        m3d.glDisableVertexAttribArray = mgl_disable_vaa;
        m3d.glVertexAttribPointer = mgl_vap;
        m3d.glUniform1i = mgl_u1i;
        m3d.glUniform1f = mgl_u1f;
        m3d.glUniform2f = mgl_u2f;
        m3d.glUniform3f = mgl_u3f;
        m3d.glUniform4f = mgl_u4f;
        m3d.glUniform4fv = mgl_u4fv;
        m3d.glUniformMatrix4fv = mgl_um4fv;
        m3d.glGetIntegerv = mgl_get_iv;
        m3d.glCullFace = mgl_cull;
        m3d.glEnable = mgl_enable;
        m3d.glDisable = mgl_disable;
        m3d.glDepthFunc = mgl_depth_func;
        m3d.glDepthMask = mgl_depth_mask;
        m3d.glBlendFunc = mgl_blend_func;
        m3d.glGenVertexArrays = mgl_gen_vaos;
        m3d.glDeleteVertexArrays = mgl_del_vaos;
        m3d.glBindVertexArray = mgl_bind_vao;
        m3d.swap_buffers = mgl_swap;

        TWD_CHECK(twd_gfx_attach_gl_procs(hw3d, &m3d, &s_mgl, 1) == 0);
        TWD_CHECK(twd_gfx_has_hw_mesh3d(hw3d) == 1);

        twd_d3dmesh_gpu_t ngpu;
        TWD_CHECK(twd_d3dmesh_upload_gfx(hw3d, &nmesh, &ngpu) == 0);
        TWD_CHECK(ngpu.vb3d != NULL && ngpu.ib != NULL);

        static const float k_id16[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        uint32_t pre_tex_uploads = s_mgl.tex_uploads;
        TWD_CHECK(twd_d3dmesh_draw_camera_gpu(
            hw3d, &nmesh, &ngpu, NULL, 0u, k_ncam, 0.0f, 0.0f, 55.0f,
            NULL, NULL, NULL, k_id16, 1u, k_nwht) == 0);
        TWD_CHECK(s_mgl.draw_elements_calls == 1u && s_mgl.draw_elements_indices_total == 6u);
        TWD_CHECK(s_mgl.uniform_mat4_calls >= 3u);
        TWD_CHECK(s_mgl.tex_uploads >= pre_tex_uploads + 2u); /* bone_gl_tex init + palette update */
        TWD_CHECK(s_mgl.program_links == 2u); /* tri + mesh3d programs */

        /* Verify custom scene atmosphere (light color/dir, ambient, fog, clip planes, unlit) */
        {
            twd_gfx_scene_env_t senv;
            twd_gfx_get_scene_env(hw3d, &senv);
            TWD_CHECK(senv.fog_max_opacity == 0.0f && senv.unlit == 0);
            senv.light_dir[0] = 0.0f; senv.light_dir[1] = 2.0f; senv.light_dir[2] = 0.0f;
            senv.light_color[0] = 1.0f; senv.light_color[1] = 0.8f; senv.light_color[2] = 0.6f;
            senv.ambient_sky[0] = 0.2f; senv.ambient_sky[1] = 0.3f; senv.ambient_sky[2] = 0.5f;
            senv.fog_color[0] = 0.8f; senv.fog_color[1] = 0.7f; senv.fog_color[2] = 0.5f;
            senv.fog_start = 2.0f; senv.fog_end = 20.0f; senv.fog_density = 0.05f;
            senv.fog_max_opacity = 0.5f;
            senv.near_clip = 0.1f; senv.far_clip = 500.0f;
            senv.unlit = 1;
            twd_gfx_set_scene_env(hw3d, &senv);
            twd_gfx_scene_env_t got;
            twd_gfx_get_scene_env(hw3d, &got);
            TWD_CHECK(got.light_dir[1] > 0.99f && got.unlit == 1 && got.far_clip == 500.0f);
            TWD_CHECK(twd_d3dmesh_draw_camera_gpu(
                hw3d, &nmesh, &ngpu, NULL, 0u, k_ncam, 0.0f, 0.0f, 60.0f,
                NULL, NULL, NULL, k_id16, 1u, k_nwht) == 0);
            TWD_CHECK(s_mgl.draw_elements_calls == 2u);
            twd_gfx_set_scene_env(hw3d, NULL);
            twd_gfx_get_scene_env(hw3d, &got);
            TWD_CHECK(got.fog_max_opacity == 0.0f && got.unlit == 0);
        }

        /* Verify alpha classification, normal/ink/detail binds, and multi-pass batch filtering */
        {
            uint8_t px_opq[16u * 16u * 4u];
            uint8_t px_cut[16u * 16u * 4u];
            uint8_t px_trs[16u * 16u * 4u];
            uint8_t px_dummy[4u * 4u * 4u];
            for (size_t pi = 0u; pi < 16u * 16u; ++pi) {
                px_opq[pi * 4u + 0u] = 180u; px_opq[pi * 4u + 1u] = 160u;
                px_opq[pi * 4u + 2u] = 140u; px_opq[pi * 4u + 3u] = 255u;
                px_cut[pi * 4u + 0u] = 80u;  px_cut[pi * 4u + 1u] = 150u;
                px_cut[pi * 4u + 2u] = 60u;
                px_cut[pi * 4u + 3u] = ((pi & 1u) == 0u) ? 255u : 0u;
                px_trs[pi * 4u + 0u] = 190u; px_trs[pi * 4u + 1u] = 210u;
                px_trs[pi * 4u + 2u] = 220u; px_trs[pi * 4u + 3u] = 96u;
            }
            memset(px_dummy, 255, sizeof(px_dummy));

            twd_gfx_texture_t *t_opq = twd_gfx_texture_create(hw3d, 16u, 16u, 0u);
            twd_gfx_texture_t *t_cut = twd_gfx_texture_create(hw3d, 16u, 16u, 0u);
            twd_gfx_texture_t *t_trs = twd_gfx_texture_create(hw3d, 16u, 16u, 0u);
            twd_gfx_texture_t *t_nrm = twd_gfx_texture_create(hw3d, 16u, 16u, 0u);
            twd_gfx_texture_t *t_ink = twd_gfx_texture_create(hw3d, 16u, 16u, 0u);
            twd_gfx_texture_t *t_det = twd_gfx_texture_create(hw3d, 16u, 16u, 0u);
            twd_gfx_texture_t *t_dmy = twd_gfx_texture_create(hw3d, 4u, 4u, 0u);
            TWD_CHECK(t_opq != NULL && t_cut != NULL && t_trs != NULL);
            TWD_CHECK(t_nrm != NULL && t_ink != NULL && t_det != NULL && t_dmy != NULL);
            TWD_CHECK(twd_gfx_texture_update(t_opq, px_opq, sizeof(px_opq)) == 0);
            TWD_CHECK(twd_gfx_texture_update(t_cut, px_cut, sizeof(px_cut)) == 0);
            TWD_CHECK(twd_gfx_texture_update(t_trs, px_trs, sizeof(px_trs)) == 0);
            TWD_CHECK(twd_gfx_texture_update(t_nrm, px_opq, sizeof(px_opq)) == 0);
            TWD_CHECK(twd_gfx_texture_update(t_ink, px_opq, sizeof(px_opq)) == 0);
            TWD_CHECK(twd_gfx_texture_update(t_det, px_opq, sizeof(px_opq)) == 0);
            TWD_CHECK(twd_gfx_texture_update(t_dmy, px_dummy, sizeof(px_dummy)) == 0);
            TWD_CHECK(twd_gfx_texture_get_alpha_class(t_opq) == TWD_BLEND_OPAQUE);
            twd_gfx_texture_set_alpha_class(t_cut, TWD_BLEND_CUTOUT);
            twd_gfx_texture_set_alpha_class(t_trs, TWD_BLEND_TRANSLUCENT);
            TWD_CHECK(twd_gfx_texture_get_alpha_class(t_cut) == TWD_BLEND_CUTOUT);
            TWD_CHECK(twd_gfx_texture_get_alpha_class(t_trs) == TWD_BLEND_TRANSLUCENT);

            twd_d3dmesh_batch_t tbatches[2];
            memset(tbatches, 0, sizeof(tbatches));
            tbatches[0].start_index = 0u;
            tbatches[0].num_indices = 3u;
            tbatches[0].num_primitives = 1u;
            tbatches[0].material_index = 0;
            tbatches[1].start_index = 3u;
            tbatches[1].num_indices = 3u;
            tbatches[1].num_primitives = 1u;
            tbatches[1].material_index = 1;
            twd_d3dmesh_t bmesh = nmesh;
            bmesh.batch_count = 2u;
            bmesh.batches = tbatches;

            twd_d3dmesh_mat_maps_t mats[2];
            memset(mats, 0, sizeof(mats));
            mats[0].diffuse = t_opq;
            mats[0].normal = t_nrm;
            mats[0].ink = t_ink;
            mats[0].detail = t_det;
            mats[1].diffuse = t_trs;
            mats[1].ink = t_dmy;
            mats[1].detail = t_dmy;

            twd_gfx_scene_env_t penv;
            twd_gfx_get_scene_env(hw3d, &penv);
            penv.render_pass = TWD_PASS_OPAQUE;
            twd_gfx_set_scene_env(hw3d, &penv);
            s_mgl.active_tex_unit_mask = 0u;
            s_mgl.draw_elements_calls = 0u;
            s_mgl.draw_elements_indices_total = 0u;
            TWD_CHECK(twd_d3dmesh_draw_camera_gpu_mat(
                hw3d, &bmesh, &ngpu, mats, 2u, k_ncam, 0.0f, 0.0f, 55.0f,
                NULL, NULL, NULL, NULL, 0u, k_nwht) == 0);
            TWD_CHECK(s_mgl.draw_elements_calls == 1u && s_mgl.draw_elements_indices_total == 3u);
            TWD_CHECK((s_mgl.active_tex_unit_mask & 0x1Du) == 0x1Du); /* units 0, 2, 3, 4 */
            TWD_CHECK(s_mgl.last_use_norm > 0.5f && s_mgl.last_use_ink > 0.5f &&
                      s_mgl.last_use_detail > 0.5f);
            TWD_CHECK(s_mgl.last_alpha_mode == (int32_t)TWD_BLEND_OPAQUE);

            penv.render_pass = TWD_PASS_TRANSLUCENT;
            twd_gfx_set_scene_env(hw3d, &penv);
            s_mgl.saw_depth_mask_off = 0u;
            s_mgl.draw_elements_calls = 0u;
            s_mgl.draw_elements_indices_total = 0u;
            TWD_CHECK(twd_d3dmesh_draw_camera_gpu_mat(
                hw3d, &bmesh, &ngpu, mats, 2u, k_ncam, 0.0f, 0.0f, 55.0f,
                NULL, NULL, NULL, NULL, 0u, k_nwht) == 0);
            TWD_CHECK(s_mgl.draw_elements_calls == 1u && s_mgl.draw_elements_indices_total == 3u);
            TWD_CHECK(s_mgl.last_alpha_mode == (int32_t)TWD_BLEND_TRANSLUCENT);
            TWD_CHECK(s_mgl.saw_depth_mask_off >= 1u);
            TWD_CHECK(s_mgl.last_use_norm < 0.5f && s_mgl.last_use_ink < 0.5f &&
                      s_mgl.last_use_detail < 0.5f); /* <= 8x8 dummy maps skipped */

            twd_gfx_set_scene_env(hw3d, NULL);
            twd_gfx_texture_destroy(t_opq);
            twd_gfx_texture_destroy(t_cut);
            twd_gfx_texture_destroy(t_trs);
            twd_gfx_texture_destroy(t_nrm);
            twd_gfx_texture_destroy(t_ink);
            twd_gfx_texture_destroy(t_det);
            twd_gfx_texture_destroy(t_dmy);
        }

        twd_d3dmesh_gpu_free(&ngpu);
        twd_gfx_device_destroy(hw3d);
        TWD_CHECK(s_mgl.active_buffers == 0 && s_mgl.active_textures == 0 &&
                  s_mgl.active_programs == 0 && s_mgl.active_vaos == 0);

        /* 3. Software fallback verification for scene fog, clip planes, and unlit skybox mode */
        {
            twd_gfx_desc_t sw_f_d;
            memset(&sw_f_d, 0, sizeof(sw_f_d));
            sw_f_d.preferred_backend = TWD_GFX_BACKEND_NONE;
            sw_f_d.width = 64u;
            sw_f_d.height = 64u;
            twd_gfx_device_t *sw = twd_gfx_device_create(&sw_f_d);
            TWD_CHECK(sw != NULL);
            static const float k_clr[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            static const float k_sw_cam[3] = {0.0f, 0.0f, 3.0f};
            static const uint8_t k_sw_wht[4] = {255u, 255u, 255u, 255u};
            twd_gfx_scene_env_t senv;
            twd_gfx_get_scene_env(sw, &senv);
            senv.fog_color[0] = 0.0f; senv.fog_color[1] = 1.0f; senv.fog_color[2] = 0.0f;
            senv.fog_start = 1.0f; senv.fog_end = 2.5f; senv.fog_density = 0.0f;
            senv.fog_max_opacity = 1.0f;
            twd_gfx_set_scene_env(sw, &senv);
            twd_gfx_clear(sw, k_clr, 1.0f, 0u);
            TWD_CHECK(twd_d3dmesh_draw_camera_gpu(
                sw, &nmesh, NULL, NULL, 0u, k_sw_cam, 0.0f, 0.0f, 55.0f,
                NULL, NULL, NULL, NULL, 0u, k_sw_wht) == 0);
            const uint8_t *bb = twd_gfx_backbuffer_data(sw, NULL, NULL, NULL);
            TWD_CHECK(bb != NULL);
            const uint8_t *mid = bb + ((32u * 64u + 19u) * 4u);
            TWD_CHECK(mid[1] >= 240u && mid[0] < 20u); /* Green fog dominates distant quad */

            /* Far clip culls object beyond far_clip */
            senv.far_clip = 2.0f;
            senv.fog_max_opacity = 0.0f;
            twd_gfx_set_scene_env(sw, &senv);
            twd_gfx_clear(sw, k_clr, 1.0f, 0u);
            TWD_CHECK(twd_d3dmesh_draw_camera_gpu(
                sw, &nmesh, NULL, NULL, 0u, k_sw_cam, 0.0f, 0.0f, 55.0f,
                NULL, NULL, NULL, NULL, 0u, k_sw_wht) == 0);
            TWD_CHECK(mid[0] == 0u && mid[1] == 0u && mid[2] == 0u);

            /* Unlit sky mode draws full color with zero lights and bypasses clip culling */
            senv.light_color[0] = 0.0f; senv.light_color[1] = 0.0f; senv.light_color[2] = 0.0f;
            senv.ambient_sky[0] = 0.0f; senv.ambient_sky[1] = 0.0f; senv.ambient_sky[2] = 0.0f;
            senv.ambient_ground[0] = 0.0f; senv.ambient_ground[1] = 0.0f; senv.ambient_ground[2] = 0.0f;
            senv.far_clip = 100.0f;
            senv.unlit = 1;
            twd_gfx_set_scene_env(sw, &senv);
            twd_gfx_clear(sw, k_clr, 1.0f, 0u);
            TWD_CHECK(twd_d3dmesh_draw_camera_gpu(
                sw, &nmesh, NULL, NULL, 0u, k_sw_cam, 0.0f, 0.0f, 55.0f,
                NULL, NULL, NULL, NULL, 0u, k_sw_wht) == 0);
            TWD_CHECK(mid[0] >= 250u && mid[1] >= 250u && mid[2] >= 250u);
            twd_gfx_device_destroy(sw);
        }
    }

#ifdef _WIN32
    {
        twd_window_t *hw_win = twd_window_create("TWD Hidden GL Check", 32, 32, 320, 240, TWD_WINDOW_NATIVE_GL);
        TWD_CHECK(twd_window_is_valid(hw_win) == 1);
        TWD_CHECK(twd_window_native_handle(hw_win) != NULL);
        int hw_cw = 0, hw_ch = 0;
        twd_window_get_client_rect(hw_win, &hw_cw, &hw_ch);
        TWD_CHECK(hw_cw == 320 && hw_ch == 240);
        twd_window_pump_events(hw_win);
        twd_window_destroy(hw_win);
    }
#endif

    /* Lua table method registration + value/closure invocation */
    {
        twd_lua_vm_t *tvm = twd_lua_vm_create();
        TWD_CHECK(tvm != NULL);
        TWD_CHECK(twd_lua_vm_set_table_cfunc(tvm, "Callback_Test", "Ping", NULL, NULL) == -1);
        twd_lua_val_t fval;
        memset(&fval, 0, sizeof(fval));
        TWD_CHECK(twd_lua_vm_call_val(tvm, &fval, 0, NULL, NULL) == -1);
        twd_lua_vm_destroy(tvm);
    }

    twd_platform_shutdown();
    printf("test_runtime: ok\n");
    return 0;
}
