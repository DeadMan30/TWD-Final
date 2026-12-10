/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_runtime.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TWD_GLYPH_ATLAS_DIM 1024
#define TWD_GLYPH_CACHE_MAX 512u

typedef struct gfx_hw_batch {
    uint32_t start_vert;
    uint32_t vert_count;
    uint32_t gl_tex;
    uint8_t use_z;
    uint8_t _pad[3];
} gfx_hw_batch_t;

typedef struct gfx_glyph_slot {
    uint64_t hash;
    int32_t ax;
    int32_t ay;
    int32_t w;
    int32_t h;
    uint8_t used;
    uint8_t _pad[7];
} gfx_glyph_slot_t;

struct twd_gfx_device {
    int32_t refs;
    int backend;
    void *native_window;
    void *backend_lib;
    int driver_caps;
    uint32_t gpu_count;
    void *vk_instance;
    void (*vk_destroy_instance)(void *instance, const void *alloc);
    void *egl_display;
    void *egl_surface;
    void *egl_context;
    void *egl_config;
    void *egl_bound_window;
    void *(*egl_create_surface)(void *dpy, void *cfg, void *win, const int32_t *attrs);
    unsigned int (*egl_make_current)(void *dpy, void *draw, void *read, void *ctx);
    unsigned int (*egl_swap_buffers)(void *dpy, void *surf);
    unsigned int (*egl_destroy_surface)(void *dpy, void *surf);
    unsigned int (*egl_destroy_context)(void *dpy, void *ctx);
    unsigned int (*egl_terminate)(void *dpy);
    void *gl_lib;
    int gl_ctx_ready;
    int is_gles;
    int (*custom_swap_buffers)(void *user);
    void *custom_swap_user;
#ifdef _WIN32
    HWND win_hwnd;
    HDC win_hdc;
    HGLRC wgl_hglrc;
    void *win_gdi_lib;
    void *win_user_lib;
    BOOL (WINAPI *wgl_delete_context)(HGLRC);
    BOOL (WINAPI *wgl_make_current)(HDC, HGLRC);
    BOOL (WINAPI *gdi_swap_buffers)(HDC);
    int (WINAPI *user_release_dc)(HWND, HDC);
#endif
    void (*gl_viewport)(int32_t x, int32_t y, int32_t w, int32_t h);
    void (*gl_scissor)(int32_t x, int32_t y, int32_t w, int32_t h);
    void (*gl_clear_color)(float r, float g, float b, float a);
    void (*gl_clear)(uint32_t mask);
    void (*gl_draw_arrays)(uint32_t mode, int32_t first, int32_t count);
    void (*gl_draw_elements)(uint32_t mode, int32_t count, uint32_t type, const void *indices);
    void (*gl_gen_buffers)(int32_t n, uint32_t *buffers);
    void (*gl_delete_buffers)(int32_t n, const uint32_t *buffers);
    void (*gl_bind_buffer)(uint32_t target, uint32_t buffer);
    void (*gl_buffer_data)(uint32_t target, ptrdiff_t size, const void *data, uint32_t usage);
    void (*gl_buffer_sub_data)(uint32_t target, ptrdiff_t offset, ptrdiff_t size, const void *data);
    void (*gl_gen_textures)(int32_t n, uint32_t *textures);
    void (*gl_delete_textures)(int32_t n, const uint32_t *textures);
    void (*gl_active_texture)(uint32_t texture);
    void (*gl_bind_texture)(uint32_t target, uint32_t texture);
    void (*gl_tex_image_2d)(uint32_t target, int32_t level, int32_t internalformat,
                            int32_t width, int32_t height, int32_t border,
                            uint32_t format, uint32_t type, const void *pixels);
    void (*gl_tex_sub_image_2d)(uint32_t target, int32_t level, int32_t xoff, int32_t yoff,
                                int32_t width, int32_t height, uint32_t format,
                                uint32_t type, const void *pixels);
    void (*gl_tex_parameter_i)(uint32_t target, uint32_t pname, int32_t param);
    uint32_t (*gl_create_shader)(uint32_t type);
    void (*gl_shader_source)(uint32_t shader, int32_t count, const char *const *str, const int32_t *len);
    void (*gl_compile_shader)(uint32_t shader);
    void (*gl_delete_shader)(uint32_t shader);
    void (*gl_get_shader_iv)(uint32_t shader, uint32_t pname, int32_t *params);
    void (*gl_get_shader_info_log)(uint32_t shader, int32_t max_len, int32_t *len, char *log);
    uint32_t (*gl_create_program)(void);
    void (*gl_attach_shader)(uint32_t program, uint32_t shader);
    void (*gl_link_program)(uint32_t program);
    void (*gl_use_program)(uint32_t program);
    void (*gl_delete_program)(uint32_t program);
    void (*gl_get_program_iv)(uint32_t program, uint32_t pname, int32_t *params);
    void (*gl_get_program_info_log)(uint32_t program, int32_t max_len, int32_t *len, char *log);
    const uint8_t *(*gl_get_string)(uint32_t name);
    uint32_t (*gl_get_error)(void);
    void (*gl_read_pixels)(int32_t x, int32_t y, int32_t w, int32_t h,
                           uint32_t format, uint32_t type, void *pixels);
    int32_t (*gl_get_attrib_location)(uint32_t program, const char *name);
    int32_t (*gl_get_uniform_location)(uint32_t program, const char *name);
    void (*gl_enable_vertex_attrib_array)(uint32_t index);
    void (*gl_disable_vertex_attrib_array)(uint32_t index);
    void (*gl_vertex_attrib_pointer)(uint32_t index, int32_t size, uint32_t type,
                                     uint8_t normalized, int32_t stride, const void *pointer);
    void (*gl_uniform_1i)(int32_t location, int32_t v0);
    void (*gl_uniform_1f)(int32_t location, float v0);
    void (*gl_uniform_2f)(int32_t location, float v0, float v1);
    void (*gl_uniform_3f)(int32_t location, float v0, float v1, float v2);
    void (*gl_uniform_4f)(int32_t location, float v0, float v1, float v2, float v3);
    void (*gl_uniform_4fv)(int32_t location, int32_t count, const float *value);
    void (*gl_uniform_matrix4fv)(int32_t location, int32_t count, uint8_t transpose, const float *value);
    void (*gl_get_integer_v)(uint32_t pname, int32_t *params);
    void (*gl_cull_face)(uint32_t mode);
    void (*gl_enable)(uint32_t cap);
    void (*gl_disable)(uint32_t cap);
    void (*gl_depth_func)(uint32_t func);
    void (*gl_depth_mask)(uint8_t flag);
    void (*gl_blend_func)(uint32_t sfactor, uint32_t dfactor);
    void (*gl_gen_vertex_arrays)(int32_t n, uint32_t *arrays);
    void (*gl_delete_vertex_arrays)(int32_t n, const uint32_t *arrays);
    void (*gl_bind_vertex_array)(uint32_t array);
    uint32_t gl_active_program;
    uint32_t tri_gl_program;
    int32_t tri_a_pos;
    int32_t tri_a_uv;
    int32_t tri_a_col;
    int32_t tri_u_viewport;
    int32_t tri_u_tex;
    int32_t tri_u_use_tex;
    int32_t tri_u_use_z;
    int tri_pipeline_failed;
    uint32_t tri_gl_vbo;
    uint32_t tri_gl_vao;
    uint32_t tri_gl_white_tex;
    uint32_t mesh3d_gl_program;
    int32_t mesh3d_a_pos;
    int32_t mesh3d_a_uv;
    int32_t mesh3d_a_nrm;
    int32_t mesh3d_a_tan;
    int32_t mesh3d_a_bi;
    int32_t mesh3d_a_bw;
    int32_t mesh3d_u_model;
    int32_t mesh3d_u_nrm_mat;
    int32_t mesh3d_u_vp;
    int32_t mesh3d_u_color;
    int32_t mesh3d_u_tex;
    int32_t mesh3d_u_use_tex;
    int32_t mesh3d_u_norm_tex;
    int32_t mesh3d_u_use_norm;
    int32_t mesh3d_u_ink_tex;
    int32_t mesh3d_u_use_ink;
    int32_t mesh3d_u_detail_tex;
    int32_t mesh3d_u_use_detail;
    int32_t mesh3d_u_alpha_mode;
    int32_t mesh3d_u_cam_pos;
    int32_t mesh3d_u_use_skin;
    int32_t mesh3d_u_bone_count;
    int32_t mesh3d_u_bone_tex;
    int32_t mesh3d_u_light_dir;
    int32_t mesh3d_u_light_col;
    int32_t mesh3d_u_amb_sky;
    int32_t mesh3d_u_amb_gnd;
    int32_t mesh3d_u_fog_col;
    int32_t mesh3d_u_fog_params;
    int32_t mesh3d_u_unlit;
    twd_gfx_scene_env_t scene_env;
    int mesh3d_pipeline_failed;
    uint32_t mesh3d_gl_vao;
    uint32_t mesh3d_bone_gl_tex;
    float *mesh3d_bone_staging;
    uint32_t overlay_gl_tex;
    uint32_t overlay_tex_w;
    uint32_t overlay_tex_h;
    int backbuffer_dirty;
    twd_gfx_texture_t *glyph_atlas_tex;
    gfx_glyph_slot_t *glyph_slots;
    uint32_t glyph_slot_count;
    int32_t glyph_pen_x;
    int32_t glyph_pen_y;
    int32_t glyph_row_h;
    twd_gfx_vertex2d_t *gpu_tri_verts;
    size_t gpu_tri_vert_count;
    size_t gpu_tri_vert_cap;
    gfx_hw_batch_t *gpu_tri_batches;
    size_t gpu_tri_batch_count;
    size_t gpu_tri_batch_cap;
    uint64_t hw_tri_flushes;
    uint64_t hw_tri_verts_submitted;
    uint64_t hw_overlay_blits;
    uint32_t width;
    uint32_t height;
    int vsync;
    uint64_t frame_index;
    uint64_t draw_calls;
    uint64_t clear_calls;
    uint64_t map_calls;
    uint64_t update_calls;
    uint32_t active_buffers;
    uint32_t active_textures;
    uint32_t topology;
    uint32_t bound_rtv_count;
    void *bound_vs;
    void *bound_ps;
    void *bound_input_layout;
    void *bound_vb;
    void *bound_ib;
    uint64_t bound_vs_hash;
    uint64_t bound_ps_hash;
    uint64_t linked_vs_hash;
    uint64_t linked_ps_hash;
    uint32_t bound_vb_gl;
    uint32_t bound_ib_gl;
    void *bound_rtvs[8];
    void *bound_dsv;
    void *bound_ps_srvs[8];
    uint32_t bound_ps_srv_gl[8];
    void *bound_vs_cbs[8];
    void *bound_ps_cbs[8];
    twd_d3d11_rect_t scissor;
    twd_shader_cache_t *shader_cache;
    uint8_t *backbuffer;
    size_t backbuffer_size;
    float *depthbuffer;
    size_t depthbuffer_elems;
    float last_clear_rgba[4];
    float last_depth;
    uint8_t last_stencil;
    twd_d3d11_viewport_t viewport;
};

struct twd_gfx_buffer {
    twd_gfx_device_t *dev;
    uint32_t kind;
    uint32_t gl_handle;
    size_t byte_size;
    void *staging;
};

struct twd_gfx_texture {
    twd_gfx_device_t *dev;
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t row_pitch;
    uint32_t gl_handle;
    uint32_t alpha_class;
    size_t byte_size;
    void *pixels;
};

int twd_gfx_select_backend(int preferred) {
    if (preferred == TWD_GFX_BACKEND_VULKAN ||
        preferred == TWD_GFX_BACKEND_GLES3 ||
        preferred == TWD_GFX_BACKEND_NONE) {
        return preferred;
    }
#ifdef __ANDROID__
    return TWD_GFX_BACKEND_GLES3;
#else
    return TWD_GFX_BACKEND_NONE;
#endif
}

typedef void *(*gfx_get_proc_fn)(const char *name);

static void *gfx_sym_resolve(void *lib, gfx_get_proc_fn get_proc, const char *name) {
    void *p = lib ? twd_dynlib_sym(lib, name) : NULL;
    if (!p && get_proc) {
        p = get_proc(name);
    }
    return p;
}

static void gfx_load_gl_procs_from_lib(
    twd_gfx_device_t *dev, void *lib, gfx_get_proc_fn get_proc, int is_gles) {
    if (!dev || (!lib && !get_proc)) return;
    typedef void (*gl_vp_fn)(int32_t, int32_t, int32_t, int32_t);
    typedef void (*gl_cc_fn)(float, float, float, float);
    typedef void (*gl_clr_fn)(uint32_t);
    typedef void (*gl_da_fn)(uint32_t, int32_t, int32_t);
    typedef void (*gl_de_fn)(uint32_t, int32_t, uint32_t, const void *);
    typedef void (*gl_gen_fn)(int32_t, uint32_t *);
    typedef void (*gl_del_fn)(int32_t, const uint32_t *);
    typedef void (*gl_bind_fn)(uint32_t, uint32_t);
    typedef void (*gl_bdata_fn)(uint32_t, ptrdiff_t, const void *, uint32_t);
    typedef void (*gl_bsub_fn)(uint32_t, ptrdiff_t, ptrdiff_t, const void *);
    typedef void (*gl_tex2d_fn)(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void *);
    typedef void (*gl_texsub_fn)(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void *);
    typedef void (*gl_texparam_fn)(uint32_t, uint32_t, int32_t);
    typedef uint32_t (*gl_mk_sh_fn)(uint32_t);
    typedef void (*gl_sh_src_fn)(uint32_t, int32_t, const char *const *, const int32_t *);
    typedef void (*gl_u32_fn)(uint32_t);
    typedef void (*gl_iv_fn)(uint32_t, uint32_t, int32_t *);
    typedef void (*gl_infolog_fn)(uint32_t, int32_t, int32_t *, char *);
    typedef const uint8_t *(*gl_str_fn)(uint32_t);
    typedef uint32_t (*gl_err_fn)(void);
    typedef void (*gl_readpx_fn)(int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, void *);
    typedef uint32_t (*gl_mk_prog_fn)(void);
    typedef void (*gl_attach_fn)(uint32_t, uint32_t);
    typedef int32_t (*gl_loc_fn)(uint32_t, const char *);
    typedef void (*gl_vap_fn)(uint32_t, int32_t, uint32_t, uint8_t, int32_t, const void *);
    typedef void (*gl_u1i_fn)(int32_t, int32_t);
    typedef void (*gl_u1f_fn)(int32_t, float);
    typedef void (*gl_u2f_fn)(int32_t, float, float);
    typedef void (*gl_u3f_fn)(int32_t, float, float, float);
    typedef void (*gl_u4f_fn)(int32_t, float, float, float, float);
    typedef void (*gl_u4fv_fn)(int32_t, int32_t, const float *);
    typedef void (*gl_um4fv_fn)(int32_t, int32_t, uint8_t, const float *);
    typedef void (*gl_getiv_fn)(uint32_t, int32_t *);
    typedef void (*gl_u8_fn)(uint8_t);
    typedef void (*gl_blend_fn)(uint32_t, uint32_t);

    dev->is_gles = is_gles ? 1 : 0;
    dev->gl_viewport = (gl_vp_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glViewport");
    dev->gl_scissor = (gl_vp_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glScissor");
    dev->gl_clear_color = (gl_cc_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glClearColor");
    dev->gl_clear = (gl_clr_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glClear");
    dev->gl_draw_arrays = (gl_da_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDrawArrays");
    dev->gl_draw_elements = (gl_de_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDrawElements");
    if (dev->gl_clear_color && dev->gl_clear && dev->gl_draw_arrays) {
        dev->driver_caps |= 4;
    }

    dev->gl_gen_buffers = (gl_gen_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGenBuffers");
    dev->gl_delete_buffers = (gl_del_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDeleteBuffers");
    dev->gl_bind_buffer = (gl_bind_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glBindBuffer");
    dev->gl_buffer_data = (gl_bdata_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glBufferData");
    dev->gl_buffer_sub_data = (gl_bsub_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glBufferSubData");
    dev->gl_gen_textures = (gl_gen_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGenTextures");
    dev->gl_delete_textures = (gl_del_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDeleteTextures");
    dev->gl_active_texture = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glActiveTexture");
    dev->gl_bind_texture = (gl_bind_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glBindTexture");
    dev->gl_tex_image_2d = (gl_tex2d_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glTexImage2D");
    dev->gl_tex_sub_image_2d = (gl_texsub_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glTexSubImage2D");
    dev->gl_tex_parameter_i = (gl_texparam_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glTexParameteri");
    dev->gl_create_shader = (gl_mk_sh_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glCreateShader");
    dev->gl_shader_source = (gl_sh_src_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glShaderSource");
    dev->gl_compile_shader = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glCompileShader");
    dev->gl_delete_shader = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDeleteShader");
    dev->gl_get_shader_iv = (gl_iv_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetShaderiv");
    dev->gl_get_shader_info_log = (gl_infolog_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetShaderInfoLog");
    dev->gl_create_program = (gl_mk_prog_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glCreateProgram");
    dev->gl_attach_shader = (gl_attach_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glAttachShader");
    dev->gl_link_program = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glLinkProgram");
    dev->gl_use_program = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUseProgram");
    dev->gl_delete_program = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDeleteProgram");
    dev->gl_get_program_iv = (gl_iv_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetProgramiv");
    dev->gl_get_program_info_log = (gl_infolog_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetProgramInfoLog");
    dev->gl_get_string = (gl_str_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetString");
    dev->gl_get_error = (gl_err_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetError");
    dev->gl_read_pixels = (gl_readpx_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glReadPixels");
    dev->gl_get_attrib_location = (gl_loc_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetAttribLocation");
    dev->gl_get_uniform_location = (gl_loc_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetUniformLocation");
    dev->gl_enable_vertex_attrib_array = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glEnableVertexAttribArray");
    dev->gl_disable_vertex_attrib_array = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDisableVertexAttribArray");
    dev->gl_vertex_attrib_pointer = (gl_vap_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glVertexAttribPointer");
    dev->gl_uniform_1i = (gl_u1i_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUniform1i");
    dev->gl_uniform_1f = (gl_u1f_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUniform1f");
    dev->gl_uniform_2f = (gl_u2f_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUniform2f");
    dev->gl_uniform_3f = (gl_u3f_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUniform3f");
    dev->gl_uniform_4f = (gl_u4f_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUniform4f");
    dev->gl_uniform_4fv = (gl_u4fv_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUniform4fv");
    dev->gl_uniform_matrix4fv = (gl_um4fv_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glUniformMatrix4fv");
    dev->gl_get_integer_v = (gl_getiv_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGetIntegerv");
    dev->gl_cull_face = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glCullFace");
    dev->gl_enable = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glEnable");
    dev->gl_disable = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDisable");
    dev->gl_depth_func = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDepthFunc");
    dev->gl_depth_mask = (gl_u8_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDepthMask");
    dev->gl_blend_func = (gl_blend_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glBlendFunc");
    dev->gl_gen_vertex_arrays = (gl_gen_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glGenVertexArrays");
    dev->gl_delete_vertex_arrays = (gl_del_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glDeleteVertexArrays");
    dev->gl_bind_vertex_array = (gl_u32_fn)(uintptr_t)gfx_sym_resolve(lib, get_proc, "glBindVertexArray");

    if (dev->gl_gen_buffers && dev->gl_buffer_data && dev->gl_gen_textures &&
        dev->gl_tex_image_2d && dev->gl_create_shader && dev->gl_create_program) {
        dev->driver_caps |= 8;
    }
}

#ifdef _WIN32
typedef PROC (WINAPI *twd_wgl_get_proc_fn)(LPCSTR);
static twd_wgl_get_proc_fn g_active_wgl_get_proc = NULL;

static void *gfx_wgl_proc_adapter(const char *name) {
    if (!g_active_wgl_get_proc || !name) return NULL;
    PROC p = g_active_wgl_get_proc(name);
    uintptr_t addr = (uintptr_t)p;
    if (addr == 0u || addr == 1u || addr == 2u || addr == 3u || addr == (uintptr_t)-1) {
        return NULL;
    }
    return (void *)addr;
}
#endif

static int gfx_is_gl_active(const twd_gfx_device_t *dev) {
    if (!dev || dev->backend != TWD_GFX_BACKEND_GLES3) return 0;
    if (!(dev->driver_caps & 4)) return 0;
    return (dev->egl_surface != NULL || dev->gl_ctx_ready != 0) ? 1 : 0;
}

static int gfx_can_hw_triangles(const twd_gfx_device_t *dev) {
    if (!gfx_is_gl_active(dev)) return 0;
    if (!(dev->driver_caps & 8)) return 0;
    if (!dev->gl_bind_buffer || !dev->gl_delete_buffers || !dev->gl_delete_textures ||
        !dev->gl_bind_texture || !dev->gl_shader_source || !dev->gl_compile_shader ||
        !dev->gl_attach_shader || !dev->gl_link_program || !dev->gl_use_program ||
        !dev->gl_get_attrib_location || !dev->gl_get_uniform_location ||
        !dev->gl_enable_vertex_attrib_array || !dev->gl_vertex_attrib_pointer ||
        !dev->gl_uniform_1i || !dev->gl_uniform_2f ||
        !dev->gl_enable || !dev->gl_disable || !dev->gl_depth_func ||
        !dev->gl_depth_mask || !dev->gl_blend_func) {
        return 0;
    }
    return !dev->tri_pipeline_failed;
}

static int gfx_can_hw_mesh3d(const twd_gfx_device_t *dev) {
    if (!gfx_can_hw_triangles(dev)) return 0;
    if (!dev->gl_draw_elements || !dev->gl_uniform_matrix4fv ||
        !dev->gl_uniform_4f || !dev->gl_uniform_1f || !dev->gl_active_texture) {
        return 0;
    }
    return !dev->mesh3d_pipeline_failed;
}

int twd_gfx_has_hw_mesh3d(const twd_gfx_device_t *dev) {
    return gfx_can_hw_mesh3d(dev);
}

static void gfx_default_scene_env(twd_gfx_scene_env_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->light_dir[0] = 0.45017f;
    out->light_dir[1] = 0.72028f;
    out->light_dir[2] = 0.53020f;
    out->light_color[0] = 0.58f;
    out->light_color[1] = 0.58f;
    out->light_color[2] = 0.58f;
    out->ambient_sky[0] = 0.44f;
    out->ambient_sky[1] = 0.44f;
    out->ambient_sky[2] = 0.44f;
    out->ambient_ground[0] = 0.28f;
    out->ambient_ground[1] = 0.28f;
    out->ambient_ground[2] = 0.28f;
    out->fog_start = 10.0f;
    out->fog_end = 100.0f;
    out->fog_density = 0.0f;
    out->fog_max_opacity = 0.0f;
    out->near_clip = 0.08f;
    out->far_clip = 2000.0f;
    out->unlit = 0;
}

void twd_gfx_set_scene_env(twd_gfx_device_t *dev, const twd_gfx_scene_env_t *env_or_null) {
    if (!dev) return;
    if (!env_or_null) {
        gfx_default_scene_env(&dev->scene_env);
        return;
    }
    twd_gfx_scene_env_t clean = *env_or_null;
    float l2 = clean.light_dir[0] * clean.light_dir[0] +
               clean.light_dir[1] * clean.light_dir[1] +
               clean.light_dir[2] * clean.light_dir[2];
    if (l2 > 1e-8f) {
        float inv = 1.0f / sqrtf(l2);
        clean.light_dir[0] *= inv;
        clean.light_dir[1] *= inv;
        clean.light_dir[2] *= inv;
    } else {
        clean.light_dir[0] = 0.45017f;
        clean.light_dir[1] = 0.72028f;
        clean.light_dir[2] = 0.53020f;
    }
    if (clean.fog_max_opacity < 0.0f) clean.fog_max_opacity = 0.0f;
    if (clean.fog_max_opacity > 1.0f) clean.fog_max_opacity = 1.0f;
    if (clean.fog_density < 0.0f) clean.fog_density = 0.0f;
    if (clean.fog_end <= clean.fog_start) clean.fog_end = clean.fog_start + 1.0f;
    if (clean.near_clip <= 0.0f) clean.near_clip = 0.08f;
    if (clean.far_clip <= clean.near_clip + 1.0f) clean.far_clip = 2000.0f;
    clean.unlit = clean.unlit ? 1 : 0;
    dev->scene_env = clean;
}

void twd_gfx_get_scene_env(const twd_gfx_device_t *dev, twd_gfx_scene_env_t *out_env) {
    if (!out_env) return;
    if (!dev) {
        gfx_default_scene_env(out_env);
        return;
    }
    *out_env = dev->scene_env;
}

twd_gfx_device_t *twd_gfx_device_create(const twd_gfx_desc_t *desc) {
    twd_gfx_device_t *dev = (twd_gfx_device_t *)calloc(1, sizeof(*dev));
    if (!dev) return NULL;
    dev->refs = 1;
    gfx_default_scene_env(&dev->scene_env);
    int pref = desc ? desc->preferred_backend : -1;
    dev->backend = twd_gfx_select_backend(pref);
    dev->native_window = desc ? desc->native_window : NULL;
    dev->width = (desc && desc->width > 0u) ? desc->width : 1280u;
    dev->height = (desc && desc->height > 0u) ? desc->height : 720u;
    dev->vsync = desc ? (desc->vsync != 0) : 1;
    dev->viewport.width = (float)dev->width;
    dev->viewport.height = (float)dev->height;
    dev->viewport.max_depth = 1.0f;
    dev->tri_a_pos = -1;
    dev->tri_a_uv = -1;
    dev->tri_a_col = -1;
    dev->tri_u_viewport = -1;
    dev->tri_u_tex = -1;
    dev->tri_u_use_tex = -1;
    dev->tri_u_use_z = -1;
    if ((size_t)dev->width <= ((size_t)-1) / 4u / (size_t)dev->height) {
        size_t bb_sz = (size_t)dev->width * (size_t)dev->height * 4u;
        dev->backbuffer = (uint8_t *)calloc(1u, bb_sz ? bb_sz : 4u);
        if (dev->backbuffer) dev->backbuffer_size = bb_sz;
    }
    dev->shader_cache = twd_shader_cache_create();

#ifdef __ANDROID__
    if (dev->backend == TWD_GFX_BACKEND_VULKAN) {
        dev->backend_lib = twd_dynlib_open("libvulkan.so");
        typedef int32_t (*vk_create_inst_fn)(const void *, const void *, void **);
        typedef int32_t (*vk_enum_gpus_fn)(void *, uint32_t *, void *);
        typedef void (*vk_destroy_inst_fn)(void *, const void *);
        vk_create_inst_fn vkCreateInst = dev->backend_lib
            ? (vk_create_inst_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "vkCreateInstance")
            : NULL;
        vk_enum_gpus_fn vkEnumGpus = dev->backend_lib
            ? (vk_enum_gpus_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "vkEnumeratePhysicalDevices")
            : NULL;
        vk_destroy_inst_fn vkDestroyInst = dev->backend_lib
            ? (vk_destroy_inst_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "vkDestroyInstance")
            : NULL;
        if (vkCreateInst && vkEnumGpus && vkDestroyInst) {
            dev->driver_caps |= 1;
            struct {
                uint32_t sType;
                uint32_t _pad0;
                const void *pNext;
                uint32_t flags;
                uint32_t _pad1;
                const void *pApplicationInfo;
                uint32_t enabledLayerCount;
                uint32_t _pad2;
                const char *const *ppEnabledLayerNames;
                uint32_t enabledExtensionCount;
                uint32_t _pad3;
                const char *const *ppEnabledExtensionNames;
            } vk_ci;
            memset(&vk_ci, 0, sizeof(vk_ci));
            vk_ci.sType = 1u; /* VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO */
            void *inst = NULL;
            if (vkCreateInst(&vk_ci, NULL, &inst) == 0 && inst) {
                uint32_t gpus = 0u;
                vkEnumGpus(inst, &gpus, NULL);
                dev->gpu_count = gpus;
                dev->vk_instance = inst;
                dev->vk_destroy_instance = vkDestroyInst;
            }
        } else {
            if (dev->backend_lib) {
                twd_dynlib_close(dev->backend_lib);
                dev->backend_lib = NULL;
            }
            dev->backend = TWD_GFX_BACKEND_GLES3;
        }
    }
    if (dev->backend == TWD_GFX_BACKEND_GLES3 && !dev->backend_lib) {
        dev->backend_lib = twd_dynlib_open("libEGL.so");
        typedef void *(*egl_get_dpy_fn)(void *);
        typedef unsigned int (*egl_init_fn)(void *, int32_t *, int32_t *);
        typedef unsigned int (*egl_choose_fn)(void *, const int32_t *, void **, int32_t, int32_t *);
        typedef void *(*egl_create_surf_fn)(void *, void *, void *, const int32_t *);
        typedef void *(*egl_create_ctx_fn)(void *, void *, void *, const int32_t *);
        typedef unsigned int (*egl_make_cur_fn)(void *, void *, void *, void *);
        typedef unsigned int (*egl_swap_fn)(void *, void *);
        typedef unsigned int (*egl_destroy_fn)(void *, void *);
        typedef unsigned int (*egl_term_fn)(void *);
        egl_get_dpy_fn getDpy = dev->backend_lib
            ? (egl_get_dpy_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglGetDisplay")
            : NULL;
        egl_init_fn eglInit = dev->backend_lib
            ? (egl_init_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglInitialize")
            : NULL;
        egl_swap_fn eglSwap = dev->backend_lib
            ? (egl_swap_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglSwapBuffers")
            : NULL;
        gfx_get_proc_fn eglProc = dev->backend_lib
            ? (gfx_get_proc_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglGetProcAddress")
            : NULL;
        if (getDpy && eglInit && eglSwap) {
            dev->driver_caps |= 2;
            void *dpy = getDpy(NULL);
            if (dpy && eglInit(dpy, NULL, NULL)) {
                dev->egl_display = dpy;
                dev->egl_swap_buffers = eglSwap;
                dev->egl_destroy_surface = (egl_destroy_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglDestroySurface");
                dev->egl_destroy_context = (egl_destroy_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglDestroyContext");
                dev->egl_terminate = (egl_term_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglTerminate");
                dev->gpu_count = 1u;
                egl_choose_fn chooseCfg = (egl_choose_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglChooseConfig");
                egl_create_surf_fn mkSurf = (egl_create_surf_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglCreateWindowSurface");
                egl_create_ctx_fn mkCtx = (egl_create_ctx_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglCreateContext");
                egl_make_cur_fn mkCur = (egl_make_cur_fn)(uintptr_t)twd_dynlib_sym(dev->backend_lib, "eglMakeCurrent");
                dev->egl_create_surface = mkSurf;
                dev->egl_make_current = mkCur;
                if (dev->native_window && chooseCfg && mkSurf && mkCtx && mkCur) {
                    static const int32_t cfg_attrs[] = {
                        0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3025, 24, 0x3040, 0x40, 0x3038
                    };
                    static const int32_t ctx_attrs[] = { 0x3098, 3, 0x3038 };
                    void *cfg = NULL;
                    int32_t ncfg = 0;
                    if (chooseCfg(dpy, cfg_attrs, &cfg, 1, &ncfg) && ncfg > 0 && cfg) {
                        dev->egl_config = cfg;
                        void *surf = mkSurf(dpy, cfg, dev->native_window, NULL);
                        void *ctx = mkCtx(dpy, cfg, NULL, ctx_attrs);
                        if (surf && ctx && mkCur(dpy, surf, surf, ctx)) {
                            dev->egl_surface = surf;
                            dev->egl_context = ctx;
                            dev->egl_bound_window = dev->native_window;
                            dev->gl_ctx_ready = 1;
                        }
                    }
                }
            }
        }
        dev->gl_lib = twd_dynlib_open("libGLESv3.so");
        if (!dev->gl_lib) dev->gl_lib = twd_dynlib_open("libGLESv2.so");
        if (dev->gl_lib || eglProc) {
            gfx_load_gl_procs_from_lib(dev, dev->gl_lib, eglProc, 1);
        }
        {
            const char *vendor = (dev->gl_ctx_ready && dev->gl_get_string)
                ? (const char *)dev->gl_get_string(0x1F00u) : "n/a";
            const char *renderer = (dev->gl_ctx_ready && dev->gl_get_string)
                ? (const char *)dev->gl_get_string(0x1F01u) : "n/a";
            twd_log("TWD-Final", "Android GLES3 init: win=%p surf=%p ctx=%p caps=0x%x vendor='%s' renderer='%s'",
                    dev->native_window, dev->egl_surface, dev->egl_context, dev->driver_caps,
                    vendor ? vendor : "?", renderer ? renderer : "?");
        }
    }
#elif defined(_WIN32)
    if (dev->backend == TWD_GFX_BACKEND_GLES3) {
        dev->gl_lib = twd_dynlib_open("opengl32.dll");
        if (dev->gl_lib) {
            typedef HGLRC (WINAPI *wgl_create_fn)(HDC);
            typedef BOOL (WINAPI *wgl_del_fn)(HGLRC);
            typedef BOOL (WINAPI *wgl_mkcur_fn)(HDC, HGLRC);
            wgl_create_fn wglCreate = (wgl_create_fn)(uintptr_t)twd_dynlib_sym(dev->gl_lib, "wglCreateContext");
            wgl_del_fn wglDel = (wgl_del_fn)(uintptr_t)twd_dynlib_sym(dev->gl_lib, "wglDeleteContext");
            wgl_mkcur_fn wglCur = (wgl_mkcur_fn)(uintptr_t)twd_dynlib_sym(dev->gl_lib, "wglMakeCurrent");
            twd_wgl_get_proc_fn wglProc =
                (twd_wgl_get_proc_fn)(uintptr_t)twd_dynlib_sym(dev->gl_lib, "wglGetProcAddress");
            dev->wgl_delete_context = wglDel;
            dev->wgl_make_current = wglCur;

            if (dev->native_window) {
                dev->win_user_lib = twd_dynlib_open("user32.dll");
                dev->win_gdi_lib = twd_dynlib_open("gdi32.dll");
                typedef BOOL (WINAPI *is_win_fn)(HWND);
                typedef HDC (WINAPI *get_dc_fn)(HWND);
                typedef int (WINAPI *rel_dc_fn)(HWND, HDC);
                typedef int (WINAPI *choose_pf_fn)(HDC, const PIXELFORMATDESCRIPTOR *);
                typedef BOOL (WINAPI *set_pf_fn)(HDC, int, const PIXELFORMATDESCRIPTOR *);
                typedef BOOL (WINAPI *swap_buf_fn)(HDC);
                is_win_fn pIsWin = dev->win_user_lib
                    ? (is_win_fn)(uintptr_t)twd_dynlib_sym(dev->win_user_lib, "IsWindow") : NULL;
                get_dc_fn pGetDC = dev->win_user_lib
                    ? (get_dc_fn)(uintptr_t)twd_dynlib_sym(dev->win_user_lib, "GetDC") : NULL;
                rel_dc_fn pRelDC = dev->win_user_lib
                    ? (rel_dc_fn)(uintptr_t)twd_dynlib_sym(dev->win_user_lib, "ReleaseDC") : NULL;
                choose_pf_fn pChoosePF = dev->win_gdi_lib
                    ? (choose_pf_fn)(uintptr_t)twd_dynlib_sym(dev->win_gdi_lib, "ChoosePixelFormat") : NULL;
                set_pf_fn pSetPF = dev->win_gdi_lib
                    ? (set_pf_fn)(uintptr_t)twd_dynlib_sym(dev->win_gdi_lib, "SetPixelFormat") : NULL;
                swap_buf_fn pSwap = dev->win_gdi_lib
                    ? (swap_buf_fn)(uintptr_t)twd_dynlib_sym(dev->win_gdi_lib, "SwapBuffers") : NULL;
                HWND hwnd = (HWND)dev->native_window;
                if (pIsWin && pIsWin(hwnd) && pGetDC && pRelDC && pChoosePF && pSetPF &&
                    wglCreate && wglCur) {
                    HDC hdc = pGetDC(hwnd);
                    if (hdc) {
                        PIXELFORMATDESCRIPTOR pfd;
                        memset(&pfd, 0, sizeof(pfd));
                        pfd.nSize = (WORD)sizeof(pfd);
                        pfd.nVersion = 1;
                        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
                        pfd.iPixelType = PFD_TYPE_RGBA;
                        pfd.cColorBits = 32;
                        pfd.cDepthBits = 24;
                        pfd.cStencilBits = 8;
                        pfd.iLayerType = PFD_MAIN_PLANE;
                        int pf = pChoosePF(hdc, &pfd);
                        if (pf > 0 && pSetPF(hdc, pf, &pfd)) {
                            HGLRC rc = wglCreate(hdc);
                            if (rc && wglCur(hdc, rc)) {
                                dev->win_hwnd = hwnd;
                                dev->win_hdc = hdc;
                                dev->wgl_hglrc = rc;
                                dev->user_release_dc = pRelDC;
                                dev->gdi_swap_buffers = pSwap;
                                dev->gl_ctx_ready = 1;
                                dev->gpu_count = 1u;
                            } else {
                                if (rc && wglDel) wglDel(rc);
                                pRelDC(hwnd, hdc);
                            }
                        } else {
                            pRelDC(hwnd, hdc);
                        }
                    }
                }
            }
            if (dev->gl_ctx_ready && wglProc) {
                g_active_wgl_get_proc = wglProc;
                gfx_load_gl_procs_from_lib(dev, dev->gl_lib, gfx_wgl_proc_adapter, 0);
                g_active_wgl_get_proc = NULL;
            } else {
                gfx_load_gl_procs_from_lib(dev, dev->gl_lib, NULL, 0);
            }
        }
    }
#else
    if (dev->backend == TWD_GFX_BACKEND_GLES3) {
        dev->gl_lib = twd_dynlib_open("libGLESv3.so");
        if (!dev->gl_lib) dev->gl_lib = twd_dynlib_open("libGLESv2.so");
        if (dev->gl_lib) {
            gfx_load_gl_procs_from_lib(dev, dev->gl_lib, NULL, 1);
        } else {
            dev->gl_lib = twd_dynlib_open("libGL.so.1");
            if (dev->gl_lib) {
                gfx_load_gl_procs_from_lib(dev, dev->gl_lib, NULL, 0);
            }
        }
    }
#endif
    return dev;
}

uint32_t twd_gfx_gpu_count(const twd_gfx_device_t *dev) {
    return dev ? dev->gpu_count : 0u;
}

int twd_gfx_has_gl_dispatch(const twd_gfx_device_t *dev) {
    if (!dev || !(dev->driver_caps & 4)) return 0;
    return (dev->driver_caps & 8) ? 2 : 1;
}

uint32_t twd_gfx_gl_compile_glsl(twd_gfx_device_t *dev, uint32_t stage, const char *glsl_src) {
    if (!dev || !glsl_src || !gfx_is_gl_active(dev) || !dev->gl_create_shader ||
        !dev->gl_shader_source || !dev->gl_compile_shader) {
        return 0u;
    }
    uint32_t gl_type = (stage == TWD_SHADER_STAGE_VS) ? 0x8B31u : 0x8B30u; /* GL_VERTEX_SHADER / GL_FRAGMENT_SHADER */
    uint32_t sh = dev->gl_create_shader(gl_type);
    if (!sh) return 0u;
    dev->gl_shader_source(sh, 1, &glsl_src, NULL);
    dev->gl_compile_shader(sh);
    if (dev->gl_get_shader_iv) {
        int32_t ok = 1;
        dev->gl_get_shader_iv(sh, 0x8B81u, &ok); /* GL_COMPILE_STATUS */
        if (!ok) {
            char msg[256];
            msg[0] = '\0';
            if (dev->gl_get_shader_info_log) {
                int32_t llen = 0;
                dev->gl_get_shader_info_log(sh, (int32_t)sizeof(msg) - 1, &llen, msg);
                msg[sizeof(msg) - 1u] = '\0';
            }
            twd_log("TWD-Final", "GLSL shader compile failed (stage=%u): %s", stage, msg);
            if (dev->gl_delete_shader) dev->gl_delete_shader(sh);
            return 0u;
        }
    }
    return sh;
}

int twd_gfx_attach_gl_procs(
    twd_gfx_device_t *dev, const twd_gfx_gl_procs_t *procs, void *swap_user, int is_gles) {
    if (!dev || !procs) return -1;
    if (dev->tri_gl_program && dev->gl_delete_program) {
        dev->gl_delete_program(dev->tri_gl_program);
        dev->tri_gl_program = 0u;
    }
    if (dev->tri_gl_vbo && dev->gl_delete_buffers) {
        dev->gl_delete_buffers(1, &dev->tri_gl_vbo);
        dev->tri_gl_vbo = 0u;
    }
    if (dev->tri_gl_vao && dev->gl_delete_vertex_arrays) {
        dev->gl_delete_vertex_arrays(1, &dev->tri_gl_vao);
        dev->tri_gl_vao = 0u;
    }
    if (dev->tri_gl_white_tex && dev->gl_delete_textures) {
        dev->gl_delete_textures(1, &dev->tri_gl_white_tex);
        dev->tri_gl_white_tex = 0u;
    }
    if (dev->overlay_gl_tex && dev->gl_delete_textures) {
        dev->gl_delete_textures(1, &dev->overlay_gl_tex);
        dev->overlay_gl_tex = 0u;
    }
    if (dev->mesh3d_gl_program && dev->gl_delete_program) {
        dev->gl_delete_program(dev->mesh3d_gl_program);
        dev->mesh3d_gl_program = 0u;
    }
    if (dev->mesh3d_gl_vao && dev->gl_delete_vertex_arrays) {
        dev->gl_delete_vertex_arrays(1, &dev->mesh3d_gl_vao);
        dev->mesh3d_gl_vao = 0u;
    }
    if (dev->mesh3d_bone_gl_tex && dev->gl_delete_textures) {
        dev->gl_delete_textures(1, &dev->mesh3d_bone_gl_tex);
        dev->mesh3d_bone_gl_tex = 0u;
    }
    dev->mesh3d_pipeline_failed = 0;
    if (dev->glyph_atlas_tex) {
        twd_gfx_texture_destroy(dev->glyph_atlas_tex);
        dev->glyph_atlas_tex = NULL;
    }
    free(dev->glyph_slots);
    dev->glyph_slots = NULL;
    dev->glyph_slot_count = 0u;
    free(dev->mesh3d_bone_staging);
    dev->mesh3d_bone_staging = NULL;
    dev->tri_pipeline_failed = 0;

    dev->gl_viewport = procs->glViewport;
    dev->gl_scissor = procs->glScissor;
    dev->gl_clear_color = procs->glClearColor;
    dev->gl_clear = procs->glClear;
    dev->gl_draw_arrays = procs->glDrawArrays;
    dev->gl_draw_elements = procs->glDrawElements;
    dev->gl_gen_buffers = procs->glGenBuffers;
    dev->gl_delete_buffers = procs->glDeleteBuffers;
    dev->gl_bind_buffer = procs->glBindBuffer;
    dev->gl_buffer_data = procs->glBufferData;
    dev->gl_buffer_sub_data = procs->glBufferSubData;
    dev->gl_gen_textures = procs->glGenTextures;
    dev->gl_delete_textures = procs->glDeleteTextures;
    dev->gl_active_texture = procs->glActiveTexture;
    dev->gl_bind_texture = procs->glBindTexture;
    dev->gl_tex_image_2d = procs->glTexImage2D;
    dev->gl_tex_sub_image_2d = procs->glTexSubImage2D;
    dev->gl_tex_parameter_i = procs->glTexParameteri;
    dev->gl_create_shader = procs->glCreateShader;
    dev->gl_shader_source = procs->glShaderSource;
    dev->gl_compile_shader = procs->glCompileShader;
    dev->gl_delete_shader = procs->glDeleteShader;
    dev->gl_get_shader_iv = procs->glGetShaderiv;
    dev->gl_create_program = procs->glCreateProgram;
    dev->gl_attach_shader = procs->glAttachShader;
    dev->gl_link_program = procs->glLinkProgram;
    dev->gl_use_program = procs->glUseProgram;
    dev->gl_delete_program = procs->glDeleteProgram;
    dev->gl_get_program_iv = procs->glGetProgramiv;
    dev->gl_get_attrib_location = procs->glGetAttribLocation;
    dev->gl_get_uniform_location = procs->glGetUniformLocation;
    dev->gl_enable_vertex_attrib_array = procs->glEnableVertexAttribArray;
    dev->gl_disable_vertex_attrib_array = procs->glDisableVertexAttribArray;
    dev->gl_vertex_attrib_pointer = procs->glVertexAttribPointer;
    dev->gl_uniform_1i = procs->glUniform1i;
    dev->gl_uniform_1f = procs->glUniform1f;
    dev->gl_uniform_2f = procs->glUniform2f;
    dev->gl_uniform_3f = procs->glUniform3f;
    dev->gl_uniform_4f = procs->glUniform4f;
    dev->gl_uniform_4fv = procs->glUniform4fv;
    dev->gl_uniform_matrix4fv = procs->glUniformMatrix4fv;
    dev->gl_get_integer_v = procs->glGetIntegerv;
    dev->gl_cull_face = procs->glCullFace;
    dev->gl_enable = procs->glEnable;
    dev->gl_disable = procs->glDisable;
    dev->gl_depth_func = procs->glDepthFunc;
    dev->gl_depth_mask = procs->glDepthMask;
    dev->gl_blend_func = procs->glBlendFunc;
    dev->gl_gen_vertex_arrays = procs->glGenVertexArrays;
    dev->gl_delete_vertex_arrays = procs->glDeleteVertexArrays;
    dev->gl_bind_vertex_array = procs->glBindVertexArray;
    dev->custom_swap_buffers = procs->swap_buffers;
    dev->custom_swap_user = swap_user;
    dev->is_gles = is_gles ? 1 : 0;

    dev->driver_caps &= ~(4 | 8);
    if (dev->gl_clear_color && dev->gl_clear && dev->gl_draw_arrays) {
        dev->driver_caps |= 4;
    }
    if (dev->gl_gen_buffers && dev->gl_buffer_data && dev->gl_gen_textures &&
        dev->gl_tex_image_2d && dev->gl_create_shader && dev->gl_create_program) {
        dev->driver_caps |= 8;
    }
    if (dev->driver_caps & 4) {
        dev->backend = TWD_GFX_BACKEND_GLES3;
        dev->gl_ctx_ready = 1;
        if (dev->gpu_count == 0u) dev->gpu_count = 1u;
    }
    return 0;
}

void twd_gfx_get_hw_stats(const twd_gfx_device_t *dev, twd_gfx_hw_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!dev) return;
    out->hw_tri_flushes = dev->hw_tri_flushes;
    out->hw_tri_verts = dev->hw_tri_verts_submitted;
    out->hw_overlay_blits = dev->hw_overlay_blits;
    out->pending_tri_verts = (uint32_t)dev->gpu_tri_vert_count;
    out->pending_tri_batches = (uint32_t)dev->gpu_tri_batch_count;
    out->tri_program = dev->tri_gl_program;
    out->tri_vbo = dev->tri_gl_vbo;
    out->overlay_tex = dev->overlay_gl_tex;
    out->hw_active = gfx_can_hw_triangles(dev);
    out->backbuffer_dirty = dev->backbuffer_dirty;
}

int twd_gfx_has_driver_symbols(const twd_gfx_device_t *dev) {
    return dev ? dev->driver_caps : 0;
}

int twd_gfx_probe_driver(const twd_gfx_device_t *dev, char *out_name, size_t cap) {
    const char *name = "Headless";
    int backend = dev ? dev->backend : twd_gfx_select_backend(-1);
    if (backend == TWD_GFX_BACKEND_VULKAN) name = "Vulkan";
    else if (backend == TWD_GFX_BACKEND_GLES3) name = "OpenGL ES 3";
    if (out_name && cap > 0u) {
        size_t n = strlen(name);
        if (n >= cap) n = cap - 1u;
        memcpy(out_name, name, n);
        out_name[n] = '\0';
    }
    return backend;
}

void twd_gfx_device_destroy(twd_gfx_device_t *dev) {
    if (!dev) return;
    if (--dev->refs > 0) return;
    twd_shader_cache_destroy(dev->shader_cache);
    dev->shader_cache = NULL;
    if (dev->tri_gl_program && dev->gl_delete_program) {
        dev->gl_delete_program(dev->tri_gl_program);
        dev->tri_gl_program = 0u;
    }
    if (dev->tri_gl_vbo && dev->gl_delete_buffers) {
        dev->gl_delete_buffers(1, &dev->tri_gl_vbo);
        dev->tri_gl_vbo = 0u;
    }
    if (dev->tri_gl_vao && dev->gl_delete_vertex_arrays) {
        dev->gl_delete_vertex_arrays(1, &dev->tri_gl_vao);
        dev->tri_gl_vao = 0u;
    }
    if (dev->tri_gl_white_tex && dev->gl_delete_textures) {
        dev->gl_delete_textures(1, &dev->tri_gl_white_tex);
        dev->tri_gl_white_tex = 0u;
    }
    if (dev->overlay_gl_tex && dev->gl_delete_textures) {
        dev->gl_delete_textures(1, &dev->overlay_gl_tex);
        dev->overlay_gl_tex = 0u;
    }
    if (dev->mesh3d_gl_program && dev->gl_delete_program) {
        dev->gl_delete_program(dev->mesh3d_gl_program);
        dev->mesh3d_gl_program = 0u;
    }
    if (dev->mesh3d_gl_vao && dev->gl_delete_vertex_arrays) {
        dev->gl_delete_vertex_arrays(1, &dev->mesh3d_gl_vao);
        dev->mesh3d_gl_vao = 0u;
    }
    if (dev->mesh3d_bone_gl_tex && dev->gl_delete_textures) {
        dev->gl_delete_textures(1, &dev->mesh3d_bone_gl_tex);
        dev->mesh3d_bone_gl_tex = 0u;
    }
    dev->mesh3d_pipeline_failed = 0;
    if (dev->glyph_atlas_tex) {
        twd_gfx_texture_destroy(dev->glyph_atlas_tex);
        dev->glyph_atlas_tex = NULL;
    }
    free(dev->glyph_slots);
    dev->glyph_slots = NULL;
    dev->glyph_slot_count = 0u;
    free(dev->mesh3d_bone_staging);
    dev->mesh3d_bone_staging = NULL;
    if (dev->gl_active_program && dev->gl_delete_program) {
        dev->gl_delete_program(dev->gl_active_program);
        dev->gl_active_program = 0u;
    }
    if (dev->egl_display) {
        if (dev->egl_make_current) {
            dev->egl_make_current(dev->egl_display, NULL, NULL, NULL);
        }
        if (dev->egl_surface && dev->egl_destroy_surface) {
            dev->egl_destroy_surface(dev->egl_display, dev->egl_surface);
        }
        if (dev->egl_context && dev->egl_destroy_context) {
            dev->egl_destroy_context(dev->egl_display, dev->egl_context);
        }
        if (dev->egl_terminate) {
            dev->egl_terminate(dev->egl_display);
        }
        dev->egl_display = NULL;
    }
#ifdef _WIN32
    if (dev->wgl_hglrc) {
        if (dev->wgl_make_current) dev->wgl_make_current(NULL, NULL);
        if (dev->wgl_delete_context) dev->wgl_delete_context(dev->wgl_hglrc);
        dev->wgl_hglrc = NULL;
    }
    if (dev->win_hwnd && dev->win_hdc && dev->user_release_dc) {
        dev->user_release_dc(dev->win_hwnd, dev->win_hdc);
        dev->win_hdc = NULL;
    }
    if (dev->win_gdi_lib) {
        twd_dynlib_close(dev->win_gdi_lib);
        dev->win_gdi_lib = NULL;
    }
    if (dev->win_user_lib) {
        twd_dynlib_close(dev->win_user_lib);
        dev->win_user_lib = NULL;
    }
#endif
    if (dev->vk_instance && dev->vk_destroy_instance) {
        dev->vk_destroy_instance(dev->vk_instance, NULL);
        dev->vk_instance = NULL;
    }
    if (dev->gl_lib) {
        twd_dynlib_close(dev->gl_lib);
        dev->gl_lib = NULL;
    }
    if (dev->backend_lib) {
        twd_dynlib_close(dev->backend_lib);
        dev->backend_lib = NULL;
    }
    free(dev->gpu_tri_verts);
    dev->gpu_tri_verts = NULL;
    free(dev->gpu_tri_batches);
    dev->gpu_tri_batches = NULL;
    free(dev->backbuffer);
    dev->backbuffer = NULL;
    dev->backbuffer_size = 0u;
    free(dev->depthbuffer);
    dev->depthbuffer = NULL;
    dev->depthbuffer_elems = 0u;
    free(dev);
}

int twd_gfx_resize(twd_gfx_device_t *dev, uint32_t width, uint32_t height) {
    if (!dev || width == 0u || height == 0u) return -1;
    if ((size_t)width <= ((size_t)-1) / 4u / (size_t)height) {
        size_t new_sz = (size_t)width * (size_t)height * 4u;
        if (new_sz != dev->backbuffer_size) {
            uint8_t *nb = (uint8_t *)calloc(1u, new_sz ? new_sz : 4u);
            if (nb) {
                free(dev->backbuffer);
                dev->backbuffer = nb;
                dev->backbuffer_size = new_sz;
            }
        }
        size_t total = (size_t)width * (size_t)height;
        if (dev->depthbuffer && total != dev->depthbuffer_elems) {
            float *nd = (float *)malloc(total * sizeof(float));
            if (nd) {
                for (size_t i = 0u; i < total; ++i) nd[i] = 1e30f;
                free(dev->depthbuffer);
                dev->depthbuffer = nd;
                dev->depthbuffer_elems = total;
            }
        }
    }
    dev->width = width;
    dev->height = height;
    return 0;
}

void twd_gfx_get_stats(const twd_gfx_device_t *dev, twd_gfx_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!dev) return;
    out->backend = dev->backend;
    out->width = dev->width;
    out->height = dev->height;
    out->frame_index = dev->frame_index;
    out->draw_calls = dev->draw_calls;
    out->clear_calls = dev->clear_calls;
    out->map_calls = dev->map_calls;
    out->update_calls = dev->update_calls;
    out->active_buffers = dev->active_buffers;
    out->active_textures = dev->active_textures;
    out->topology = dev->topology;
    out->bound_rtv_count = dev->bound_rtv_count;
    out->scissor_right = dev->scissor.right;
    out->scissor_bottom = dev->scissor.bottom;
    out->cached_shaders = twd_shader_cache_count(dev->shader_cache);
    twd_shader_cache_stats(dev->shader_cache, &out->shader_cache_hits, &out->shader_cache_misses);
    memcpy(out->last_clear_rgba, dev->last_clear_rgba, sizeof(out->last_clear_rgba));
}

twd_shader_cache_t *twd_gfx_get_shader_cache(twd_gfx_device_t *dev) {
    return dev ? dev->shader_cache : NULL;
}

static uint32_t buf_kind_to_gl_target(uint32_t kind) {
    if (kind == TWD_GFX_BUF_INDEX) return 0x8893u;    /* GL_ELEMENT_ARRAY_BUFFER */
    if (kind == TWD_GFX_BUF_CONSTANT) return 0x8A11u; /* GL_UNIFORM_BUFFER */
    return 0x8892u;                                   /* GL_ARRAY_BUFFER */
}

static void sync_gl_buffer(twd_gfx_buffer_t *buf) {
    if (!buf || !buf->dev || !gfx_is_gl_active(buf->dev) ||
        !buf->dev->gl_bind_buffer || !buf->dev->gl_buffer_sub_data) {
        return;
    }
    if (!buf->gl_handle) return;
    uint32_t tgt = buf_kind_to_gl_target(buf->kind);
    buf->dev->gl_bind_buffer(tgt, buf->gl_handle);
    buf->dev->gl_buffer_sub_data(tgt, 0, (ptrdiff_t)buf->byte_size, buf->staging);
}

static void sync_gl_texture(twd_gfx_texture_t *tex) {
    if (!tex || !tex->dev || !gfx_is_gl_active(tex->dev) ||
        !tex->dev->gl_bind_texture || !tex->dev->gl_tex_sub_image_2d) {
        return;
    }
    if (!tex->gl_handle || !tex->pixels) return;
    tex->dev->gl_bind_texture(0x0DE1u, tex->gl_handle); /* GL_TEXTURE_2D */
    tex->dev->gl_tex_sub_image_2d(0x0DE1u, 0, 0, 0, (int32_t)tex->width, (int32_t)tex->height,
                                  0x1908u, 0x1401u, tex->pixels); /* GL_RGBA, GL_UNSIGNED_BYTE */
}

static uint32_t ensure_tex_gl_handle(twd_gfx_device_t *dev, twd_gfx_texture_t *tex) {
    if (!dev || !tex) return 0u;
    if (tex->gl_handle != 0u) return tex->gl_handle;
    if (!gfx_is_gl_active(dev) || !dev->gl_gen_textures || !dev->gl_bind_texture || !dev->gl_tex_image_2d) {
        return 0u;
    }
    dev->gl_gen_textures(1, &tex->gl_handle);
    if (tex->gl_handle) {
        dev->gl_bind_texture(0x0DE1u, tex->gl_handle);
        if (dev->gl_tex_parameter_i) {
            dev->gl_tex_parameter_i(0x0DE1u, 0x2801u, 0x2601); /* MIN_FILTER = LINEAR */
            dev->gl_tex_parameter_i(0x0DE1u, 0x2800u, 0x2601); /* MAG_FILTER = LINEAR */
        }
        dev->gl_tex_image_2d(0x0DE1u, 0, 0x1908, (int32_t)tex->width, (int32_t)tex->height,
                             0, 0x1908u, 0x1401u, tex->pixels);
    }
    return tex->gl_handle;
}

twd_gfx_buffer_t *twd_gfx_buffer_create(
    twd_gfx_device_t *dev, uint32_t kind, size_t byte_size, const void *initial_data) {
    if (!dev || byte_size == 0u) return NULL;
    twd_gfx_buffer_t *buf = (twd_gfx_buffer_t *)calloc(1, sizeof(*buf));
    if (!buf) return NULL;
    buf->staging = malloc(byte_size);
    if (!buf->staging) {
        free(buf);
        return NULL;
    }
    if (initial_data) {
        memcpy(buf->staging, initial_data, byte_size);
    } else {
        memset(buf->staging, 0, byte_size);
    }
    buf->dev = dev;
    buf->kind = kind;
    buf->byte_size = byte_size;
    if (gfx_is_gl_active(dev) && dev->gl_gen_buffers && dev->gl_bind_buffer && dev->gl_buffer_data) {
        uint32_t tgt = buf_kind_to_gl_target(kind);
        dev->gl_gen_buffers(1, &buf->gl_handle);
        if (buf->gl_handle) {
            dev->gl_bind_buffer(tgt, buf->gl_handle);
            dev->gl_buffer_data(tgt, (ptrdiff_t)byte_size, buf->staging, 0x88E8u); /* GL_DYNAMIC_DRAW */
        }
    }
    dev->active_buffers++;
    return buf;
}

int twd_gfx_buffer_update(twd_gfx_buffer_t *buf, const void *data, size_t byte_size) {
    if (!buf || !data || byte_size > buf->byte_size) return -1;
    memcpy(buf->staging, data, byte_size);
    sync_gl_buffer(buf);
    return 0;
}

const void *twd_gfx_buffer_data(const twd_gfx_buffer_t *buf, size_t *out_size) {
    if (!buf) {
        if (out_size) *out_size = 0u;
        return NULL;
    }
    if (out_size) *out_size = buf->byte_size;
    return buf->staging;
}

void twd_gfx_buffer_destroy(twd_gfx_buffer_t *buf) {
    if (!buf) return;
    if (buf->gl_handle && buf->dev && buf->dev->gl_delete_buffers) {
        buf->dev->gl_delete_buffers(1, &buf->gl_handle);
        buf->gl_handle = 0u;
    }
    if (buf->dev && buf->dev->active_buffers > 0u) {
        buf->dev->active_buffers--;
    }
    free(buf->staging);
    free(buf);
}

twd_gfx_texture_t *twd_gfx_texture_create(
    twd_gfx_device_t *dev, uint32_t width, uint32_t height, uint32_t format) {
    if (!dev || width == 0u || height == 0u) return NULL;
    if ((size_t)width > ((size_t)-1) / 4u / (size_t)height) return NULL;
    twd_gfx_texture_t *tex = (twd_gfx_texture_t *)calloc(1, sizeof(*tex));
    if (!tex) return NULL;
    tex->row_pitch = width * 4u;
    tex->byte_size = (size_t)tex->row_pitch * (size_t)height;
    tex->pixels = calloc(1, tex->byte_size ? tex->byte_size : 4u);
    if (!tex->pixels) {
        free(tex);
        return NULL;
    }
    tex->dev = dev;
    tex->width = width;
    tex->height = height;
    tex->format = format;
    (void)ensure_tex_gl_handle(dev, tex);
    dev->active_textures++;
    return tex;
}

int twd_gfx_texture_update(twd_gfx_texture_t *tex, const void *pixels, size_t byte_size) {
    if (!tex || !pixels || !tex->pixels || byte_size == 0u) return -1;
    size_t copy_bytes = byte_size;
    if (copy_bytes > tex->byte_size) copy_bytes = tex->byte_size;
    memcpy(tex->pixels, pixels, copy_bytes);
    if (tex->gl_handle == 0u && tex->dev) {
        (void)ensure_tex_gl_handle(tex->dev, tex);
    } else {
        sync_gl_texture(tex);
    }
    return 0;
}

const void *twd_gfx_texture_data(const twd_gfx_texture_t *tex, size_t *out_size) {
    if (!tex) {
        if (out_size) *out_size = 0u;
        return NULL;
    }
    if (out_size) *out_size = tex->byte_size;
    return tex->pixels;
}

void twd_gfx_texture_get_size(const twd_gfx_texture_t *tex, uint32_t *out_w, uint32_t *out_h) {
    if (out_w) *out_w = tex ? tex->width : 0u;
    if (out_h) *out_h = tex ? tex->height : 0u;
}

void twd_gfx_texture_set_alpha_class(twd_gfx_texture_t *tex, uint32_t alpha_class) {
    if (tex) tex->alpha_class = alpha_class;
}

uint32_t twd_gfx_texture_get_alpha_class(const twd_gfx_texture_t *tex) {
    return tex ? tex->alpha_class : TWD_BLEND_OPAQUE;
}

void twd_gfx_texture_destroy(twd_gfx_texture_t *tex) {
    if (!tex) return;
    if (tex->gl_handle && tex->dev && tex->dev->gl_delete_textures) {
        tex->dev->gl_delete_textures(1, &tex->gl_handle);
        tex->gl_handle = 0u;
    }
    if (tex->dev && tex->dev->active_textures > 0u) {
        tex->dev->active_textures--;
    }
    free(tex->pixels);
    free(tex);
}

static void gfx_sync_android_egl_surface(twd_gfx_device_t *dev) {
#ifdef __ANDROID__
    if (!dev || dev->backend != TWD_GFX_BACKEND_GLES3 || !dev->egl_display ||
        !dev->egl_context || !dev->egl_config || !dev->egl_create_surface ||
        !dev->egl_make_current || !dev->egl_destroy_surface) {
        return;
    }
    void *cur_win = twd_android_get_native_window();
    if (cur_win == dev->egl_bound_window) return;
    if (dev->egl_surface) {
        dev->egl_make_current(dev->egl_display, NULL, NULL, NULL);
        dev->egl_destroy_surface(dev->egl_display, dev->egl_surface);
        dev->egl_surface = NULL;
    }
    dev->egl_bound_window = cur_win;
    if (cur_win) {
        void *surf = dev->egl_create_surface(dev->egl_display, dev->egl_config, cur_win, NULL);
        if (surf && dev->egl_make_current(dev->egl_display, surf, surf, dev->egl_context)) {
            dev->egl_surface = surf;
            dev->gl_ctx_ready = 1;
            twd_log("TWD-Final", "EGL surface rebound: win=%p surf=%p", cur_win, surf);
        } else {
            if (surf) dev->egl_destroy_surface(dev->egl_display, surf);
            dev->gl_ctx_ready = 0;
            twd_log("TWD-Final", "EGL surface rebind FAILED for win=%p", cur_win);
        }
    } else {
        dev->gl_ctx_ready = 0;
        twd_log("TWD-Final", "EGL surface detached (window destroyed)");
    }
#else
    (void)dev;
#endif
}

void twd_gfx_begin_frame(twd_gfx_device_t *dev) {
    gfx_sync_android_egl_surface(dev);
}

static uint8_t clamp_f_u8(float v) {
    if (v <= 0.0f) return 0u;
    if (v >= 1.0f) return 255u;
    return (uint8_t)(v * 255.0f + 0.5f);
}

void twd_gfx_clear(twd_gfx_device_t *dev, const float rgba[4], float depth, uint8_t stencil) {
    if (!dev) return;
    dev->gpu_tri_vert_count = 0u;
    dev->gpu_tri_batch_count = 0u;
    int hw_on = gfx_can_hw_triangles(dev);
    if (rgba) {
        memcpy(dev->last_clear_rgba, rgba, sizeof(dev->last_clear_rgba));
        if (dev->backbuffer && dev->backbuffer_size >= (size_t)dev->width * (size_t)dev->height * 4u) {
            if (hw_on) {
                memset(dev->backbuffer, 0, (size_t)dev->width * (size_t)dev->height * 4u);
            } else {
                uint8_t r = clamp_f_u8(rgba[0]);
                uint8_t g = clamp_f_u8(rgba[1]);
                uint8_t b = clamp_f_u8(rgba[2]);
                uint8_t a = clamp_f_u8(rgba[3]);
                size_t total = (size_t)dev->width * (size_t)dev->height;
                for (size_t i = 0u; i < total; ++i) {
                    dev->backbuffer[i * 4u + 0u] = r;
                    dev->backbuffer[i * 4u + 1u] = g;
                    dev->backbuffer[i * 4u + 2u] = b;
                    dev->backbuffer[i * 4u + 3u] = a;
                }
            }
        }
        dev->backbuffer_dirty = 0;
        if (gfx_is_gl_active(dev) && dev->gl_clear_color && dev->gl_clear) {
            if (dev->gl_depth_mask) dev->gl_depth_mask(1u);
            dev->gl_clear_color(rgba[0], rgba[1], rgba[2], rgba[3]);
            dev->gl_clear(0x00004000u | 0x00000100u | 0x00000400u); /* COLOR | DEPTH | STENCIL */
        }
    } else if (gfx_is_gl_active(dev) && dev->gl_clear) {
        if (dev->gl_depth_mask) dev->gl_depth_mask(1u);
        dev->gl_clear(0x00000100u | 0x00000400u); /* GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT */
    }
    if (dev->depthbuffer) {
        size_t total = (size_t)dev->width * (size_t)dev->height;
        if (total <= dev->depthbuffer_elems) {
            for (size_t i = 0u; i < total; ++i) dev->depthbuffer[i] = 1e30f;
        }
    }
    dev->last_depth = depth;
    dev->last_stencil = stencil;
    dev->clear_calls++;
}

const uint8_t *twd_gfx_backbuffer_data(
    const twd_gfx_device_t *dev, uint32_t *out_w, uint32_t *out_h, size_t *out_size) {
    if (!dev || !dev->backbuffer) {
        if (out_w) *out_w = 0u;
        if (out_h) *out_h = 0u;
        if (out_size) *out_size = 0u;
        return NULL;
    }
    if (out_w) *out_w = dev->width;
    if (out_h) *out_h = dev->height;
    if (out_size) *out_size = dev->backbuffer_size;
    return dev->backbuffer;
}

static void gfx_flush_hw_triangles(twd_gfx_device_t *dev);

int twd_gfx_readback_rgba(
    twd_gfx_device_t *dev, uint8_t *out_rgba, uint32_t width, uint32_t height) {
    if (!dev || !out_rgba || width == 0u || height == 0u) return -1;
    if (width != dev->width || height != dev->height) return -1;
    if (gfx_is_gl_active(dev) && dev->gl_read_pixels) {
        if (gfx_can_hw_triangles(dev)) {
            gfx_flush_hw_triangles(dev);
        }
        dev->gl_read_pixels(0, 0, (int32_t)width, (int32_t)height, 0x1908u, 0x1401u, out_rgba);
        size_t row_bytes = (size_t)width * 4u;
        uint8_t *tmp = (uint8_t *)malloc(row_bytes);
        if (tmp) {
            for (uint32_t y = 0u; y < height / 2u; ++y) {
                uint8_t *r0 = out_rgba + (size_t)y * row_bytes;
                uint8_t *r1 = out_rgba + (size_t)(height - 1u - y) * row_bytes;
                memcpy(tmp, r0, row_bytes);
                memcpy(r0, r1, row_bytes);
                memcpy(r1, tmp, row_bytes);
            }
            free(tmp);
        }
        return 0;
    }
    if (!dev->backbuffer || dev->backbuffer_size < (size_t)width * (size_t)height * 4u) {
        return -1;
    }
    memcpy(out_rgba, dev->backbuffer, (size_t)width * (size_t)height * 4u);
    return 0;
}

static int gfx_queue_hw_triangle(
    twd_gfx_device_t *dev,
    const twd_gfx_texture_t *tex_or_null,
    const twd_gfx_vertex2d_t v[3],
    int use_z) {
    if (!dev || !v) return -1;
    uint32_t gl_tex = 0u;
    if (tex_or_null) {
        twd_gfx_texture_t *mtex = (twd_gfx_texture_t *)(uintptr_t)tex_or_null;
        gl_tex = ensure_tex_gl_handle(dev, mtex);
    }
    if (dev->gpu_tri_vert_count + 3u > dev->gpu_tri_vert_cap) {
        size_t new_cap = dev->gpu_tri_vert_cap ? (dev->gpu_tri_vert_cap * 2u) : 1024u;
        while (new_cap < dev->gpu_tri_vert_count + 3u) new_cap *= 2u;
        twd_gfx_vertex2d_t *nv = (twd_gfx_vertex2d_t *)realloc(
            dev->gpu_tri_verts, new_cap * sizeof(twd_gfx_vertex2d_t));
        if (!nv) return -1;
        dev->gpu_tri_verts = nv;
        dev->gpu_tri_vert_cap = new_cap;
    }
    uint32_t start_vert = (uint32_t)dev->gpu_tri_vert_count;
    memcpy(&dev->gpu_tri_verts[start_vert], v, 3u * sizeof(twd_gfx_vertex2d_t));
    dev->gpu_tri_vert_count += 3u;

    uint8_t uz = use_z ? 1u : 0u;
    if (dev->gpu_tri_batch_count > 0u) {
        gfx_hw_batch_t *last = &dev->gpu_tri_batches[dev->gpu_tri_batch_count - 1u];
        if (last->gl_tex == gl_tex && last->use_z == uz &&
            last->start_vert + last->vert_count == start_vert) {
            last->vert_count += 3u;
            return 0;
        }
    }
    if (dev->gpu_tri_batch_count + 1u > dev->gpu_tri_batch_cap) {
        size_t new_cap = dev->gpu_tri_batch_cap ? (dev->gpu_tri_batch_cap * 2u) : 64u;
        gfx_hw_batch_t *nb = (gfx_hw_batch_t *)realloc(
            dev->gpu_tri_batches, new_cap * sizeof(gfx_hw_batch_t));
        if (!nb) return -1;
        dev->gpu_tri_batches = nb;
        dev->gpu_tri_batch_cap = new_cap;
    }
    gfx_hw_batch_t *b = &dev->gpu_tri_batches[dev->gpu_tri_batch_count++];
    b->start_vert = start_vert;
    b->vert_count = 3u;
    b->gl_tex = gl_tex;
    b->use_z = uz;
    return 0;
}

static uint32_t gfx_link_gl_program(
    twd_gfx_device_t *dev, const char *vs_src, const char *fs_src) {
    if (!dev || !vs_src || !fs_src) return 0u;
    uint32_t vs = twd_gfx_gl_compile_glsl(dev, TWD_SHADER_STAGE_VS, vs_src);
    uint32_t fs = twd_gfx_gl_compile_glsl(dev, TWD_SHADER_STAGE_PS, fs_src);
    if (!vs || !fs) {
        if (vs && dev->gl_delete_shader) dev->gl_delete_shader(vs);
        if (fs && dev->gl_delete_shader) dev->gl_delete_shader(fs);
        return 0u;
    }
    uint32_t prog = dev->gl_create_program();
    if (!prog) {
        if (dev->gl_delete_shader) {
            dev->gl_delete_shader(vs);
            dev->gl_delete_shader(fs);
        }
        return 0u;
    }
    dev->gl_attach_shader(prog, vs);
    dev->gl_attach_shader(prog, fs);
    dev->gl_link_program(prog);
    if (dev->gl_delete_shader) {
        dev->gl_delete_shader(vs);
        dev->gl_delete_shader(fs);
    }
    if (dev->gl_get_program_iv) {
        int32_t ok = 1;
        dev->gl_get_program_iv(prog, 0x8B82u, &ok); /* GL_LINK_STATUS */
        if (!ok) {
            char msg[256];
            msg[0] = '\0';
            if (dev->gl_get_program_info_log) {
                int32_t llen = 0;
                dev->gl_get_program_info_log(prog, (int32_t)sizeof(msg) - 1, &llen, msg);
                msg[sizeof(msg) - 1u] = '\0';
            }
            twd_log("TWD-Final", "GLSL program link failed: %s", msg);
            if (dev->gl_delete_program) dev->gl_delete_program(prog);
            return 0u;
        }
    }
    return prog;
}

static uint32_t ensure_buf_gl_handle(twd_gfx_device_t *dev, const twd_gfx_buffer_t *cbuf) {
    if (!dev || !cbuf) return 0u;
    twd_gfx_buffer_t *buf = (twd_gfx_buffer_t *)(uintptr_t)cbuf;
    if (buf->gl_handle != 0u) return buf->gl_handle;
    if (!gfx_is_gl_active(dev) || !dev->gl_gen_buffers ||
        !dev->gl_bind_buffer || !dev->gl_buffer_data) {
        return 0u;
    }
    uint32_t tgt = buf_kind_to_gl_target(buf->kind);
    dev->gl_gen_buffers(1, &buf->gl_handle);
    if (buf->gl_handle) {
        dev->gl_bind_buffer(tgt, buf->gl_handle);
        dev->gl_buffer_data(tgt, (ptrdiff_t)buf->byte_size, buf->staging, 0x88E4u); /* GL_STATIC_DRAW */
    }
    return buf->gl_handle;
}

static int ensure_hw_tri_pipeline(twd_gfx_device_t *dev) {
    if (!dev || !gfx_can_hw_triangles(dev)) return -1;
    if (dev->tri_gl_program != 0u && dev->tri_gl_vbo != 0u) return 0;

    static const char k_es3_vs[] =
        "#version 300 es\n"
        "precision highp float;\n"
        "in vec3 a_pos;\n"
        "in vec2 a_uv;\n"
        "in vec4 a_col;\n"
        "uniform vec2 u_viewport;\n"
        "uniform float u_use_z;\n"
        "out vec2 v_uv;\n"
        "out vec4 v_col;\n"
        "out float v_z_mode;\n"
        "void main() {\n"
        "    float nx = (a_pos.x / max(u_viewport.x, 1.0)) * 2.0 - 1.0;\n"
        "    float ny = 1.0 - (a_pos.y / max(u_viewport.y, 1.0)) * 2.0;\n"
        "    float nz = (u_use_z > 0.5) ? clamp((a_pos.z - 10.0) / (max(a_pos.z, 0.001) + 10.0), -0.9999, 0.9999) : 0.0;\n"
        "    gl_Position = vec4(nx, ny, nz, 1.0);\n"
        "    v_uv = a_uv;\n"
        "    v_col = a_col;\n"
        "    v_z_mode = u_use_z;\n"
        "}\n";
    static const char k_es3_fs[] =
        "#version 300 es\n"
        "precision mediump float;\n"
        "in vec2 v_uv;\n"
        "in vec4 v_col;\n"
        "in float v_z_mode;\n"
        "uniform sampler2D u_tex;\n"
        "uniform float u_use_tex;\n"
        "out vec4 o_frag;\n"
        "void main() {\n"
        "    vec4 c = v_col;\n"
        "    if (u_use_tex > 0.5) c *= texture(u_tex, v_uv);\n"
        "    float cut = (v_z_mode > 0.5 && u_use_tex > 0.5) ? 0.15 : 0.002;\n"
        "    if (c.a <= cut) discard;\n"
        "    o_frag = c;\n"
        "}\n";
    static const char k_gl120_vs[] =
        "#version 120\n"
        "attribute vec3 a_pos;\n"
        "attribute vec2 a_uv;\n"
        "attribute vec4 a_col;\n"
        "uniform vec2 u_viewport;\n"
        "uniform float u_use_z;\n"
        "varying vec2 v_uv;\n"
        "varying vec4 v_col;\n"
        "varying float v_z_mode;\n"
        "void main() {\n"
        "    float nx = (a_pos.x / max(u_viewport.x, 1.0)) * 2.0 - 1.0;\n"
        "    float ny = 1.0 - (a_pos.y / max(u_viewport.y, 1.0)) * 2.0;\n"
        "    float nz = (u_use_z > 0.5) ? clamp((a_pos.z - 10.0) / (max(a_pos.z, 0.001) + 10.0), -0.9999, 0.9999) : 0.0;\n"
        "    gl_Position = vec4(nx, ny, nz, 1.0);\n"
        "    v_uv = a_uv;\n"
        "    v_col = a_col;\n"
        "    v_z_mode = u_use_z;\n"
        "}\n";
    static const char k_gl120_fs[] =
        "#version 120\n"
        "varying vec2 v_uv;\n"
        "varying vec4 v_col;\n"
        "varying float v_z_mode;\n"
        "uniform sampler2D u_tex;\n"
        "uniform float u_use_tex;\n"
        "void main() {\n"
        "    vec4 c = v_col;\n"
        "    if (u_use_tex > 0.5) c *= texture2D(u_tex, v_uv);\n"
        "    float cut = (v_z_mode > 0.5 && u_use_tex > 0.5) ? 0.15 : 0.002;\n"
        "    if (c.a <= cut) discard;\n"
        "    gl_FragColor = c;\n"
        "}\n";

    const char *vs_src = dev->is_gles ? k_es3_vs : k_gl120_vs;
    const char *fs_src = dev->is_gles ? k_es3_fs : k_gl120_fs;
    uint32_t prog = gfx_link_gl_program(dev, vs_src, fs_src);
    if (!prog) {
        dev->tri_pipeline_failed = 1;
        return -1;
    }

    dev->tri_gl_program = prog;
    dev->tri_a_pos = dev->gl_get_attrib_location(prog, "a_pos");
    dev->tri_a_uv = dev->gl_get_attrib_location(prog, "a_uv");
    dev->tri_a_col = dev->gl_get_attrib_location(prog, "a_col");
    dev->tri_u_viewport = dev->gl_get_uniform_location(prog, "u_viewport");
    dev->tri_u_tex = dev->gl_get_uniform_location(prog, "u_tex");
    dev->tri_u_use_tex = dev->gl_get_uniform_location(prog, "u_use_tex");
    dev->tri_u_use_z = dev->gl_get_uniform_location(prog, "u_use_z");

    if (dev->gl_gen_vertex_arrays && !dev->tri_gl_vao) {
        dev->gl_gen_vertex_arrays(1, &dev->tri_gl_vao);
    }
    if (!dev->tri_gl_vbo) {
        dev->gl_gen_buffers(1, &dev->tri_gl_vbo);
    }
    if (!dev->tri_gl_white_tex) {
        static const uint8_t k_white_px[4] = {255u, 255u, 255u, 255u};
        dev->gl_gen_textures(1, &dev->tri_gl_white_tex);
        if (dev->tri_gl_white_tex) {
            dev->gl_bind_texture(0x0DE1u, dev->tri_gl_white_tex);
            if (dev->gl_tex_parameter_i) {
                dev->gl_tex_parameter_i(0x0DE1u, 0x2801u, 0x2600); /* NEAREST */
                dev->gl_tex_parameter_i(0x0DE1u, 0x2800u, 0x2600);
            }
            dev->gl_tex_image_2d(0x0DE1u, 0, 0x1908, 1, 1, 0, 0x1908u, 0x1401u, k_white_px);
        }
    }
    if (!dev->tri_gl_vbo) {
        dev->tri_pipeline_failed = 1;
        return -1;
    }
#ifdef __ANDROID__
    twd_log("TWD-Final", "GLES3 tri pipeline ready: prog=%u vbo=%u white_tex=%u",
            dev->tri_gl_program, dev->tri_gl_vbo, dev->tri_gl_white_tex);
#endif
    return 0;
}

static int ensure_hw_mesh3d_pipeline(twd_gfx_device_t *dev) {
    if (!dev || !gfx_can_hw_mesh3d(dev)) return -1;
    if (dev->mesh3d_gl_program != 0u && dev->mesh3d_bone_gl_tex != 0u) return 0;
    if (ensure_hw_tri_pipeline(dev) != 0) {
        dev->mesh3d_pipeline_failed = 1;
        return -1;
    }

    static const char k_m3d_vs_body[] =
        "in vec3 a_pos;\n"
        "in vec2 a_uv;\n"
        "in vec3 a_nrm;\n"
        "in vec4 a_tan;\n"
        "in vec4 a_bone_idx;\n"
        "in vec4 a_bone_w;\n"
        "uniform mat4 u_model;\n"
        "uniform mat4 u_nrm_mat;\n"
        "uniform mat4 u_vp;\n"
        "uniform float u_use_skin;\n"
        "uniform float u_bone_count;\n"
        "uniform sampler2D u_bone_tex;\n"
        "out vec2 v_uv;\n"
        "out vec3 v_world_pos;\n"
        "out vec3 v_world_n;\n"
        "out vec4 v_world_t;\n"
        "out float v_view_depth;\n"
        "void main() {\n"
        "    vec3 pos = a_pos;\n"
        "    vec3 nrm = a_nrm;\n"
        "    vec3 tan3 = a_tan.xyz;\n"
        "    if (u_use_skin > 0.5) {\n"
        "        vec3 sp = vec3(0.0);\n"
        "        vec3 sn = vec3(0.0);\n"
        "        vec3 st = vec3(0.0);\n"
        "        float wsum = 0.0;\n"
        "        int maxb = int(u_bone_count + 0.5);\n"
        "        for (int k = 0; k < 4; ++k) {\n"
        "            float w = a_bone_w[k];\n"
        "            if (w > 0.00001) {\n"
        "                int bi = int(a_bone_idx[k] + 0.5);\n"
        "                if (bi >= 0 && bi < maxb) {\n"
        "                    vec4 r0 = texelFetch(u_bone_tex, ivec2(0, bi), 0);\n"
        "                    vec4 r1 = texelFetch(u_bone_tex, ivec2(1, bi), 0);\n"
        "                    vec4 r2 = texelFetch(u_bone_tex, ivec2(2, bi), 0);\n"
        "                    vec4 p4 = vec4(a_pos, 1.0);\n"
        "                    sp += w * vec3(dot(r0, p4), dot(r1, p4), dot(r2, p4));\n"
        "                    sn += w * vec3(dot(r0.xyz, a_nrm), dot(r1.xyz, a_nrm), dot(r2.xyz, a_nrm));\n"
        "                    st += w * vec3(dot(r0.xyz, a_tan.xyz), dot(r1.xyz, a_tan.xyz), dot(r2.xyz, a_tan.xyz));\n"
        "                } else {\n"
        "                    sp += w * a_pos;\n"
        "                    sn += w * a_nrm;\n"
        "                    st += w * a_tan.xyz;\n"
        "                }\n"
        "                wsum += w;\n"
        "            }\n"
        "        }\n"
        "        if (wsum > 0.00001) {\n"
        "            pos = sp / wsum;\n"
        "            nrm = sn;\n"
        "            tan3 = st;\n"
        "        }\n"
        "    }\n"
        "    vec4 wp = u_model * vec4(pos, 1.0);\n"
        "    v_world_pos = wp.xyz;\n"
        "    gl_Position = u_vp * wp;\n"
        "    v_view_depth = max(gl_Position.w, 0.0);\n"
        "    vec3 wn = (u_nrm_mat * vec4(nrm, 0.0)).xyz;\n"
        "    v_world_n = (dot(wn, wn) > 1e-6) ? normalize(wn) : vec3(0.0, 1.0, 0.0);\n"
        "    vec3 wt = (u_model * vec4(tan3, 0.0)).xyz;\n"
        "    v_world_t = vec4((dot(wt, wt) > 1e-6) ? normalize(wt) : vec3(1.0, 0.0, 0.0), a_tan.w);\n"
        "    v_uv = a_uv;\n"
        "}\n";
    static const char k_m3d_fs_body[] =
        "in vec2 v_uv;\n"
        "in vec3 v_world_pos;\n"
        "in vec3 v_world_n;\n"
        "in vec4 v_world_t;\n"
        "in float v_view_depth;\n"
        "uniform sampler2D u_tex;\n"
        "uniform float u_use_tex;\n"
        "uniform sampler2D u_norm_tex;\n"
        "uniform float u_use_norm;\n"
        "uniform sampler2D u_ink_tex;\n"
        "uniform float u_use_ink;\n"
        "uniform sampler2D u_detail_tex;\n"
        "uniform float u_use_detail;\n"
        "uniform float u_alpha_mode;\n"
        "uniform vec3 u_cam_pos;\n"
        "uniform vec4 u_color;\n"
        "uniform vec3 u_light_dir;\n"
        "uniform vec3 u_light_col;\n"
        "uniform vec3 u_amb_sky;\n"
        "uniform vec3 u_amb_gnd;\n"
        "uniform vec3 u_fog_col;\n"
        "uniform vec4 u_fog_params;\n"
        "uniform float u_unlit;\n"
        "out vec4 o_frag;\n"
        "void main() {\n"
        "    vec4 tex_c = (u_use_tex > 0.5) ? texture(u_tex, v_uv) : vec4(1.0);\n"
        "    vec3 base_rgb = u_color.rgb * tex_c.rgb;\n"
        "    float alpha = u_color.a * tex_c.a;\n"
        "    if (u_alpha_mode > 0.5 && u_alpha_mode < 1.5) {\n"
        "        if (u_use_tex > 0.5 && alpha <= 0.35) discard;\n"
        "    } else if (u_alpha_mode < 0.5) {\n"
        "        if (u_use_tex > 0.5 && alpha <= 0.15) discard;\n"
        "    }\n"
        "    if (alpha <= 0.002) discard;\n"
        "    vec3 lit_rgb;\n"
        "    if (u_unlit > 0.5) {\n"
        "        lit_rgb = base_rgb;\n"
        "    } else {\n"
        "        vec3 geom_n = (dot(v_world_n, v_world_n) > 1e-6) ? normalize(v_world_n) : vec3(0.0, 1.0, 0.0);\n"
        "        vec3 n = geom_n;\n"
        "        if (u_use_norm > 0.5) {\n"
        "            vec2 nxy = texture(u_norm_tex, v_uv).xy * 2.0 - 1.0;\n"
        "            float nz = sqrt(max(1.0 - dot(nxy, nxy), 0.0));\n"
        "            vec3 tr = v_world_t.xyz;\n"
        "            if (dot(tr, tr) > 1e-6) {\n"
        "                vec3 t = tr - geom_n * dot(geom_n, tr);\n"
        "                if (dot(t, t) > 1e-6) {\n"
        "                    t = normalize(t);\n"
        "                    vec3 b = cross(geom_n, t) * (v_world_t.w < 0.0 ? -1.0 : 1.0);\n"
        "                    n = normalize(t * nxy.x + b * nxy.y + geom_n * nz);\n"
        "                }\n"
        "            }\n"
        "        }\n"
        "        vec3 ldir = (dot(u_light_dir, u_light_dir) > 1e-6) ? normalize(u_light_dir) : vec3(0.45017, 0.72028, 0.53020);\n"
        "        float ndotl = max(dot(n, ldir), 0.0);\n"
        "        float toon_l = mix(ndotl, smoothstep(0.14, 0.62, ndotl), 0.45);\n"
        "        float hemi = clamp(n.y * 0.5 + 0.5, 0.0, 1.0);\n"
        "        vec3 shade = clamp(mix(u_amb_gnd, u_amb_sky, hemi) + u_light_col * toon_l, vec3(0.05), vec3(1.25));\n"
        "        lit_rgb = base_rgb * shade;\n"
        "        if (u_use_detail > 0.5) {\n"
        "            float det = texture(u_detail_tex, v_uv * 2.0).r;\n"
        "            lit_rgb *= (0.90 + 0.20 * det);\n"
        "        }\n"
        "        vec3 vdir = u_cam_pos - v_world_pos;\n"
        "        float vlen2 = dot(vdir, vdir);\n"
        "        if (vlen2 > 1e-6) vdir *= inversesqrt(vlen2);\n"
        "        else vdir = vec3(0.0, 0.0, 1.0);\n"
        "        if (u_alpha_mode < 1.5) {\n"
        "            if (u_use_ink > 0.5) {\n"
        "                float ink_v = texture(u_ink_tex, v_uv).r;\n"
        "                float ink_w = mix(0.22, 0.68, 1.0 - toon_l);\n"
        "                lit_rgb *= (1.0 - ink_v * ink_w * 0.65);\n"
        "            }\n"
        "            float fres = 1.0 - max(dot(geom_n, vdir), 0.0);\n"
        "            float sil = smoothstep(0.76, 0.94, fres);\n"
        "            lit_rgb *= (1.0 - 0.52 * sil * (0.45 + 0.55 * (1.0 - toon_l)));\n"
        "        } else {\n"
        "            float gf = pow(clamp(1.0 - max(dot(n, vdir), 0.0), 0.0, 1.0), 2.5);\n"
        "            lit_rgb += u_light_col * (0.18 + 0.42 * gf);\n"
        "            alpha = clamp(alpha + 0.12 * gf, 0.0, 0.95);\n"
        "        }\n"
        "    }\n"
        "    float fog_max = u_fog_params.w;\n"
        "    if (fog_max > 0.0001) {\n"
        "        float d = max(v_view_depth - u_fog_params.x, 0.0);\n"
        "        float fog_f = (u_fog_params.z > 0.0001)\n"
        "            ? (1.0 - exp(-u_fog_params.z * d))\n"
        "            : (d / max(u_fog_params.y - u_fog_params.x, 0.001));\n"
        "        float eff_max = (u_unlit > 0.5) ? (fog_max * 0.35) : fog_max;\n"
        "        fog_f = clamp(fog_f, 0.0, 1.0) * eff_max;\n"
        "        lit_rgb = mix(lit_rgb, u_fog_col, fog_f);\n"
        "    }\n"
        "    o_frag = vec4(lit_rgb, alpha);\n"
        "}\n";

    char vs_buf[sizeof(k_m3d_vs_body) + 64];
    char fs_buf[sizeof(k_m3d_fs_body) + 64];
    const char *vs_hdr = dev->is_gles
        ? "#version 300 es\nprecision highp float;\n"
        : "#version 130\n";
    const char *fs_hdr = dev->is_gles
        ? "#version 300 es\nprecision mediump float;\n"
        : "#version 130\n";
    snprintf(vs_buf, sizeof(vs_buf), "%s%s", vs_hdr, k_m3d_vs_body);
    snprintf(fs_buf, sizeof(fs_buf), "%s%s", fs_hdr, k_m3d_fs_body);

    uint32_t prog = gfx_link_gl_program(dev, vs_buf, fs_buf);
    if (!prog) {
        dev->mesh3d_pipeline_failed = 1;
        return -1;
    }

    dev->mesh3d_gl_program = prog;
    dev->mesh3d_a_pos = dev->gl_get_attrib_location(prog, "a_pos");
    dev->mesh3d_a_uv = dev->gl_get_attrib_location(prog, "a_uv");
    dev->mesh3d_a_nrm = dev->gl_get_attrib_location(prog, "a_nrm");
    dev->mesh3d_a_tan = dev->gl_get_attrib_location(prog, "a_tan");
    dev->mesh3d_a_bi = dev->gl_get_attrib_location(prog, "a_bone_idx");
    dev->mesh3d_a_bw = dev->gl_get_attrib_location(prog, "a_bone_w");
    dev->mesh3d_u_model = dev->gl_get_uniform_location(prog, "u_model");
    dev->mesh3d_u_nrm_mat = dev->gl_get_uniform_location(prog, "u_nrm_mat");
    dev->mesh3d_u_vp = dev->gl_get_uniform_location(prog, "u_vp");
    dev->mesh3d_u_color = dev->gl_get_uniform_location(prog, "u_color");
    dev->mesh3d_u_tex = dev->gl_get_uniform_location(prog, "u_tex");
    dev->mesh3d_u_use_tex = dev->gl_get_uniform_location(prog, "u_use_tex");
    dev->mesh3d_u_norm_tex = dev->gl_get_uniform_location(prog, "u_norm_tex");
    dev->mesh3d_u_use_norm = dev->gl_get_uniform_location(prog, "u_use_norm");
    dev->mesh3d_u_ink_tex = dev->gl_get_uniform_location(prog, "u_ink_tex");
    dev->mesh3d_u_use_ink = dev->gl_get_uniform_location(prog, "u_use_ink");
    dev->mesh3d_u_detail_tex = dev->gl_get_uniform_location(prog, "u_detail_tex");
    dev->mesh3d_u_use_detail = dev->gl_get_uniform_location(prog, "u_use_detail");
    dev->mesh3d_u_alpha_mode = dev->gl_get_uniform_location(prog, "u_alpha_mode");
    dev->mesh3d_u_cam_pos = dev->gl_get_uniform_location(prog, "u_cam_pos");
    dev->mesh3d_u_use_skin = dev->gl_get_uniform_location(prog, "u_use_skin");
    dev->mesh3d_u_bone_count = dev->gl_get_uniform_location(prog, "u_bone_count");
    dev->mesh3d_u_bone_tex = dev->gl_get_uniform_location(prog, "u_bone_tex");
    dev->mesh3d_u_light_dir = dev->gl_get_uniform_location(prog, "u_light_dir");
    dev->mesh3d_u_light_col = dev->gl_get_uniform_location(prog, "u_light_col");
    dev->mesh3d_u_amb_sky = dev->gl_get_uniform_location(prog, "u_amb_sky");
    dev->mesh3d_u_amb_gnd = dev->gl_get_uniform_location(prog, "u_amb_gnd");
    dev->mesh3d_u_fog_col = dev->gl_get_uniform_location(prog, "u_fog_col");
    dev->mesh3d_u_fog_params = dev->gl_get_uniform_location(prog, "u_fog_params");
    dev->mesh3d_u_unlit = dev->gl_get_uniform_location(prog, "u_unlit");

    if (dev->gl_gen_vertex_arrays && !dev->mesh3d_gl_vao) {
        dev->gl_gen_vertex_arrays(1, &dev->mesh3d_gl_vao);
    }
    if (!dev->mesh3d_bone_staging) {
        dev->mesh3d_bone_staging = (float *)calloc(TWD_SKEL_MAX_BONES * 12u, sizeof(float));
        if (!dev->mesh3d_bone_staging) {
            dev->mesh3d_pipeline_failed = 1;
            return -1;
        }
    }
    if (!dev->mesh3d_bone_gl_tex) {
        dev->gl_gen_textures(1, &dev->mesh3d_bone_gl_tex);
        if (dev->mesh3d_bone_gl_tex) {
            dev->gl_active_texture(0x84C1u); /* GL_TEXTURE1 */
            dev->gl_bind_texture(0x0DE1u, dev->mesh3d_bone_gl_tex);
            if (dev->gl_tex_parameter_i) {
                dev->gl_tex_parameter_i(0x0DE1u, 0x2801u, 0x2600); /* GL_NEAREST */
                dev->gl_tex_parameter_i(0x0DE1u, 0x2800u, 0x2600);
                dev->gl_tex_parameter_i(0x0DE1u, 0x2802u, 0x812F); /* GL_CLAMP_TO_EDGE */
                dev->gl_tex_parameter_i(0x0DE1u, 0x2803u, 0x812F);
            }
            dev->gl_tex_image_2d(0x0DE1u, 0, 0x8814 /* GL_RGBA32F */,
                                 3, (int32_t)TWD_SKEL_MAX_BONES, 0,
                                 0x1908u, 0x1406u /* GL_FLOAT */, dev->mesh3d_bone_staging);
            dev->gl_active_texture(0x84C0u); /* GL_TEXTURE0 */
        }
    }
    if (!dev->mesh3d_bone_gl_tex) {
        dev->mesh3d_pipeline_failed = 1;
        return -1;
    }
#ifdef __ANDROID__
    twd_log("TWD-Final", "GLES3 mesh3d pipeline ready: prog=%u bone_tex=%u",
            dev->mesh3d_gl_program, dev->mesh3d_bone_gl_tex);
#endif
    return 0;
}

static void gfx_draw_gl_vertex_batches(
    twd_gfx_device_t *dev,
    const twd_gfx_vertex2d_t *verts,
    size_t vert_count,
    const gfx_hw_batch_t *batches,
    size_t batch_count) {
    if (!dev || !verts || vert_count == 0u || !batches || batch_count == 0u) return;
    if (ensure_hw_tri_pipeline(dev) != 0) return;

    if (dev->gl_viewport) {
        dev->gl_viewport(0, 0, (int32_t)dev->width, (int32_t)dev->height);
    }
    dev->gl_disable(0x0B44u); /* GL_CULL_FACE */
    dev->gl_disable(0x0C11u); /* GL_SCISSOR_TEST */
    dev->gl_enable(0x0BE2u);  /* GL_BLEND */
    dev->gl_blend_func(0x0302u, 0x0303u); /* GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA */

    dev->gl_use_program(dev->tri_gl_program);
    if (dev->tri_u_viewport >= 0) {
        dev->gl_uniform_2f(dev->tri_u_viewport, (float)dev->width, (float)dev->height);
    }
    if (dev->tri_u_tex >= 0) {
        dev->gl_uniform_1i(dev->tri_u_tex, 0);
    }

    if (dev->tri_gl_vao && dev->gl_bind_vertex_array) {
        dev->gl_bind_vertex_array(dev->tri_gl_vao);
    }
    dev->gl_bind_buffer(0x8892u, dev->tri_gl_vbo);
    dev->gl_buffer_data(
        0x8892u,
        (ptrdiff_t)(vert_count * sizeof(twd_gfx_vertex2d_t)),
        verts,
        0x88E0u); /* GL_STREAM_DRAW */

    int32_t stride = (int32_t)sizeof(twd_gfx_vertex2d_t);
    if (dev->tri_a_pos >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->tri_a_pos);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->tri_a_pos, 3, 0x1406u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex2d_t, x));
    }
    if (dev->tri_a_uv >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->tri_a_uv);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->tri_a_uv, 2, 0x1406u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex2d_t, u));
    }
    if (dev->tri_a_col >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->tri_a_col);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->tri_a_col, 4, 0x1401u, 1u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex2d_t, rgba));
    }

    for (size_t i = 0u; i < batch_count; ++i) {
        const gfx_hw_batch_t *b = &batches[i];
        if (b->use_z) {
            dev->gl_enable(0x0B71u); /* GL_DEPTH_TEST */
            dev->gl_depth_func(0x0201u); /* GL_LESS */
            dev->gl_depth_mask(1u);
            if (dev->tri_u_use_z >= 0 && dev->gl_uniform_1f) {
                dev->gl_uniform_1f(dev->tri_u_use_z, 1.0f);
            }
        } else {
            dev->gl_disable(0x0B71u);
            dev->gl_depth_mask(0u);
            if (dev->tri_u_use_z >= 0 && dev->gl_uniform_1f) {
                dev->gl_uniform_1f(dev->tri_u_use_z, 0.0f);
            }
        }
        if (dev->gl_active_texture) dev->gl_active_texture(0x84C0u); /* GL_TEXTURE0 */
        uint32_t bind_tex = b->gl_tex ? b->gl_tex : dev->tri_gl_white_tex;
        dev->gl_bind_texture(0x0DE1u, bind_tex);
        if (dev->tri_u_use_tex >= 0 && dev->gl_uniform_1f) {
            dev->gl_uniform_1f(dev->tri_u_use_tex, b->gl_tex ? 1.0f : 0.0f);
        }
        dev->gl_draw_arrays(0x0004u, (int32_t)b->start_vert, (int32_t)b->vert_count);
    }

    if (dev->gl_disable_vertex_attrib_array) {
        if (dev->tri_a_pos >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->tri_a_pos);
        if (dev->tri_a_uv >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->tri_a_uv);
        if (dev->tri_a_col >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->tri_a_col);
    }
    if (dev->tri_gl_vao && dev->gl_bind_vertex_array) {
        dev->gl_bind_vertex_array(0u);
    }
}

static void gfx_flush_hw_triangles(twd_gfx_device_t *dev) {
    if (!dev || dev->gpu_tri_vert_count == 0u || !gfx_can_hw_triangles(dev)) return;
    gfx_draw_gl_vertex_batches(
        dev,
        dev->gpu_tri_verts,
        dev->gpu_tri_vert_count,
        dev->gpu_tri_batches,
        dev->gpu_tri_batch_count);
    dev->hw_tri_flushes++;
    dev->hw_tri_verts_submitted += dev->gpu_tri_vert_count;
    dev->gpu_tri_vert_count = 0u;
    dev->gpu_tri_batch_count = 0u;
}

int twd_gfx_draw_mesh3d_batches(
    twd_gfx_device_t *dev,
    const twd_gfx_buffer_t *vb3d,
    const twd_gfx_buffer_t *ib,
    uint32_t index_stride,
    const twd_gfx_mesh3d_batch_t *batches,
    uint32_t batch_count,
    const float model_mat_col[16],
    const float normal_mat_col[16],
    const float view_proj_col[16],
    const float *skin_palette_row4x4_or_null,
    uint32_t skin_bone_count,
    const uint8_t rgba[4]) {
    if (!dev || !vb3d || !ib || !batches || batch_count == 0u ||
        !model_mat_col || !normal_mat_col || !view_proj_col ||
        (index_stride != 2u && index_stride != 4u)) {
        return -1;
    }
    if (!gfx_can_hw_mesh3d(dev)) return -1;

    gfx_flush_hw_triangles(dev);
    if (ensure_hw_mesh3d_pipeline(dev) != 0) return -1;

    uint32_t gl_vb = ensure_buf_gl_handle(dev, vb3d);
    uint32_t gl_ib = ensure_buf_gl_handle(dev, ib);
    if (!gl_vb || !gl_ib) return -1;

    if (dev->gl_viewport) {
        dev->gl_viewport(0, 0, (int32_t)dev->width, (int32_t)dev->height);
    }
    dev->gl_disable(0x0B44u); /* GL_CULL_FACE */
    dev->gl_disable(0x0C11u); /* GL_SCISSOR_TEST */
    dev->gl_enable(0x0BE2u);  /* GL_BLEND */
    dev->gl_blend_func(0x0302u, 0x0303u); /* GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA */
    dev->gl_enable(0x0B71u);  /* GL_DEPTH_TEST */
    dev->gl_depth_func(0x0203u); /* GL_LEQUAL */
    dev->gl_depth_mask(1u);

    dev->gl_use_program(dev->mesh3d_gl_program);
    if (dev->mesh3d_u_model >= 0) {
        dev->gl_uniform_matrix4fv(dev->mesh3d_u_model, 1, 0u, model_mat_col);
    }
    if (dev->mesh3d_u_nrm_mat >= 0) {
        dev->gl_uniform_matrix4fv(dev->mesh3d_u_nrm_mat, 1, 0u, normal_mat_col);
    }
    if (dev->mesh3d_u_vp >= 0) {
        dev->gl_uniform_matrix4fv(dev->mesh3d_u_vp, 1, 0u, view_proj_col);
    }
    static const uint8_t k_def_rgba[4] = {255u, 255u, 255u, 255u};
    const uint8_t *tint = rgba ? rgba : k_def_rgba;
    if (dev->mesh3d_u_color >= 0) {
        dev->gl_uniform_4f(dev->mesh3d_u_color,
                           (float)tint[0] / 255.0f,
                           (float)tint[1] / 255.0f,
                           (float)tint[2] / 255.0f,
                           (float)tint[3] / 255.0f);
    }
    if (dev->mesh3d_u_tex >= 0) {
        dev->gl_uniform_1i(dev->mesh3d_u_tex, 0);
    }
    if (dev->mesh3d_u_bone_tex >= 0) {
        dev->gl_uniform_1i(dev->mesh3d_u_bone_tex, 1);
    }
    if (dev->mesh3d_u_norm_tex >= 0) {
        dev->gl_uniform_1i(dev->mesh3d_u_norm_tex, 2);
    }
    if (dev->mesh3d_u_ink_tex >= 0) {
        dev->gl_uniform_1i(dev->mesh3d_u_ink_tex, 3);
    }
    if (dev->mesh3d_u_detail_tex >= 0) {
        dev->gl_uniform_1i(dev->mesh3d_u_detail_tex, 4);
    }
    if (dev->gl_uniform_3f) {
        if (dev->mesh3d_u_cam_pos >= 0) {
            dev->gl_uniform_3f(dev->mesh3d_u_cam_pos,
                               dev->scene_env.cam_pos[0], dev->scene_env.cam_pos[1], dev->scene_env.cam_pos[2]);
        }
        if (dev->mesh3d_u_light_dir >= 0) {
            dev->gl_uniform_3f(dev->mesh3d_u_light_dir,
                               dev->scene_env.light_dir[0], dev->scene_env.light_dir[1], dev->scene_env.light_dir[2]);
        }
        if (dev->mesh3d_u_light_col >= 0) {
            dev->gl_uniform_3f(dev->mesh3d_u_light_col,
                               dev->scene_env.light_color[0], dev->scene_env.light_color[1], dev->scene_env.light_color[2]);
        }
        if (dev->mesh3d_u_amb_sky >= 0) {
            dev->gl_uniform_3f(dev->mesh3d_u_amb_sky,
                               dev->scene_env.ambient_sky[0], dev->scene_env.ambient_sky[1], dev->scene_env.ambient_sky[2]);
        }
        if (dev->mesh3d_u_amb_gnd >= 0) {
            dev->gl_uniform_3f(dev->mesh3d_u_amb_gnd,
                               dev->scene_env.ambient_ground[0], dev->scene_env.ambient_ground[1], dev->scene_env.ambient_ground[2]);
        }
        if (dev->mesh3d_u_fog_col >= 0) {
            dev->gl_uniform_3f(dev->mesh3d_u_fog_col,
                               dev->scene_env.fog_color[0], dev->scene_env.fog_color[1], dev->scene_env.fog_color[2]);
        }
    }
    if (dev->gl_uniform_4f && dev->mesh3d_u_fog_params >= 0) {
        dev->gl_uniform_4f(dev->mesh3d_u_fog_params,
                           dev->scene_env.fog_start, dev->scene_env.fog_end,
                           dev->scene_env.fog_density, dev->scene_env.fog_max_opacity);
    }
    if (dev->mesh3d_u_unlit >= 0) {
        dev->gl_uniform_1f(dev->mesh3d_u_unlit, dev->scene_env.unlit ? 1.0f : 0.0f);
    }

    uint32_t use_bones = (skin_palette_row4x4_or_null && skin_bone_count > 0u) ? skin_bone_count : 0u;
    if (use_bones > TWD_SKEL_MAX_BONES) use_bones = TWD_SKEL_MAX_BONES;
    if (use_bones > 0u) {
        for (uint32_t bi = 0u; bi < use_bones; ++bi) {
            const float *m = skin_palette_row4x4_or_null + (size_t)bi * 16u;
            float *dst = dev->mesh3d_bone_staging + (size_t)bi * 12u;
            memcpy(dst + 0u, m + 0u, 4u * sizeof(float));
            memcpy(dst + 4u, m + 4u, 4u * sizeof(float));
            memcpy(dst + 8u, m + 8u, 4u * sizeof(float));
        }
        dev->gl_active_texture(0x84C1u); /* GL_TEXTURE1 */
        dev->gl_bind_texture(0x0DE1u, dev->mesh3d_bone_gl_tex);
        if (dev->gl_tex_sub_image_2d) {
            dev->gl_tex_sub_image_2d(0x0DE1u, 0, 0, 0, 3, (int32_t)use_bones,
                                     0x1908u, 0x1406u, dev->mesh3d_bone_staging);
        } else {
            dev->gl_tex_image_2d(0x0DE1u, 0, 0x8814, 3, (int32_t)TWD_SKEL_MAX_BONES, 0,
                                 0x1908u, 0x1406u, dev->mesh3d_bone_staging);
        }
        dev->gl_active_texture(0x84C0u); /* GL_TEXTURE0 */
    } else {
        dev->gl_active_texture(0x84C1u);
        dev->gl_bind_texture(0x0DE1u, dev->mesh3d_bone_gl_tex);
        dev->gl_active_texture(0x84C0u);
    }
    dev->gl_uniform_1f(dev->mesh3d_u_use_skin, (use_bones > 0u) ? 1.0f : 0.0f);
    if (dev->mesh3d_u_bone_count >= 0) {
        dev->gl_uniform_1f(dev->mesh3d_u_bone_count, (float)use_bones);
    }

    if (dev->mesh3d_gl_vao && dev->gl_bind_vertex_array) {
        dev->gl_bind_vertex_array(dev->mesh3d_gl_vao);
    }
    dev->gl_bind_buffer(0x8892u, gl_vb);
    dev->gl_bind_buffer(0x8893u, gl_ib);

    int32_t stride = (int32_t)sizeof(twd_gfx_vertex3d_t);
    if (dev->mesh3d_a_pos >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->mesh3d_a_pos);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->mesh3d_a_pos, 3, 0x1406u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex3d_t, pos));
    }
    if (dev->mesh3d_a_uv >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->mesh3d_a_uv);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->mesh3d_a_uv, 2, 0x1406u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex3d_t, uv));
    }
    if (dev->mesh3d_a_nrm >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->mesh3d_a_nrm);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->mesh3d_a_nrm, 3, 0x1406u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex3d_t, normal));
    }
    if (dev->mesh3d_a_tan >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->mesh3d_a_tan);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->mesh3d_a_tan, 4, 0x1406u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex3d_t, tangent));
    }
    if (dev->mesh3d_a_bi >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->mesh3d_a_bi);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->mesh3d_a_bi, 4, 0x1401u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex3d_t, bone_idx));
    }
    if (dev->mesh3d_a_bw >= 0) {
        dev->gl_enable_vertex_attrib_array((uint32_t)dev->mesh3d_a_bw);
        dev->gl_vertex_attrib_pointer(
            (uint32_t)dev->mesh3d_a_bw, 4, 0x1406u, 0u, stride,
            (const void *)(uintptr_t)offsetof(twd_gfx_vertex3d_t, bone_weight));
    }

    uint32_t gl_idx_type = (index_stride == 4u) ? 0x1405u : 0x1403u;
    for (uint32_t bi = 0u; bi < batch_count; ++bi) {
        const twd_gfx_mesh3d_batch_t *b = &batches[bi];
        if (b->index_count == 0u) continue;
        dev->gl_depth_mask(b->blend_mode == TWD_BLEND_TRANSLUCENT ? 0u : 1u);
        if (dev->mesh3d_u_alpha_mode >= 0) {
            dev->gl_uniform_1f(dev->mesh3d_u_alpha_mode, (float)b->blend_mode);
        }

        uint32_t gtex = 0u;
        if (b->tex_or_null) {
            twd_gfx_texture_t *mtex = (twd_gfx_texture_t *)(uintptr_t)b->tex_or_null;
            gtex = ensure_tex_gl_handle(dev, mtex);
        }
        if (dev->gl_active_texture) dev->gl_active_texture(0x84C0u);
        if (gtex != 0u) {
            dev->gl_bind_texture(0x0DE1u, gtex);
            if (dev->mesh3d_u_use_tex >= 0) dev->gl_uniform_1f(dev->mesh3d_u_use_tex, 1.0f);
        } else {
            dev->gl_bind_texture(0x0DE1u, dev->tri_gl_white_tex);
            if (dev->mesh3d_u_use_tex >= 0) dev->gl_uniform_1f(dev->mesh3d_u_use_tex, 0.0f);
        }

        /* Aux textures on GL_TEXTURE2 (normal), GL_TEXTURE3 (ink), GL_TEXTURE4 (detail) */
        const twd_gfx_texture_t *aux_tex[3];
        int32_t aux_locs[3];
        aux_tex[0] = b->normal_tex_or_null;
        aux_tex[1] = b->ink_tex_or_null;
        aux_tex[2] = b->detail_tex_or_null;
        aux_locs[0] = dev->mesh3d_u_use_norm;
        aux_locs[1] = dev->mesh3d_u_use_ink;
        aux_locs[2] = dev->mesh3d_u_use_detail;
        for (int ai = 0; ai < 3; ++ai) {
            uint32_t gt = 0u;
            if (aux_tex[ai] && aux_tex[ai]->width > 8u && aux_tex[ai]->height > 8u) {
                twd_gfx_texture_t *mt = (twd_gfx_texture_t *)(uintptr_t)aux_tex[ai];
                gt = ensure_tex_gl_handle(dev, mt);
            }
            if (dev->gl_active_texture) dev->gl_active_texture(0x84C2u + (uint32_t)ai);
            dev->gl_bind_texture(0x0DE1u, (gt != 0u) ? gt : dev->tri_gl_white_tex);
            if (aux_locs[ai] >= 0) dev->gl_uniform_1f(aux_locs[ai], (gt != 0u) ? 1.0f : 0.0f);
        }
        if (dev->gl_active_texture) dev->gl_active_texture(0x84C0u);

        const void *idx_ptr = (const void *)((uintptr_t)b->start_index * (uintptr_t)index_stride);
        dev->gl_draw_elements(0x0004u, (int32_t)b->index_count, gl_idx_type, idx_ptr);
        dev->draw_calls++;
        dev->hw_tri_verts_submitted += (uint64_t)b->index_count;
    }
    dev->gl_depth_mask(1u);

    if (dev->gl_disable_vertex_attrib_array) {
        if (dev->mesh3d_a_pos >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->mesh3d_a_pos);
        if (dev->mesh3d_a_uv >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->mesh3d_a_uv);
        if (dev->mesh3d_a_nrm >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->mesh3d_a_nrm);
        if (dev->mesh3d_a_tan >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->mesh3d_a_tan);
        if (dev->mesh3d_a_bi >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->mesh3d_a_bi);
        if (dev->mesh3d_a_bw >= 0) dev->gl_disable_vertex_attrib_array((uint32_t)dev->mesh3d_a_bw);
    }
    dev->gl_bind_buffer(0x8892u, 0u);
    dev->gl_bind_buffer(0x8893u, 0u);
    if (dev->mesh3d_gl_vao && dev->gl_bind_vertex_array) {
        dev->gl_bind_vertex_array(0u);
    }
    return 0;
}

static void gfx_fill_quad_verts(
    twd_gfx_vertex2d_t q[6],
    float x0, float y0, float x1, float y1,
    float u0, float v0, float u1, float v1,
    const uint8_t rgba[4]) {
    float px[6];
    float py[6];
    float pu[6];
    float pv[6];
    px[0] = x0; px[1] = x1; px[2] = x1; px[3] = x0; px[4] = x1; px[5] = x0;
    py[0] = y0; py[1] = y0; py[2] = y1; py[3] = y0; py[4] = y1; py[5] = y1;
    pu[0] = u0; pu[1] = u1; pu[2] = u1; pu[3] = u0; pu[4] = u1; pu[5] = u0;
    pv[0] = v0; pv[1] = v0; pv[2] = v1; pv[3] = v0; pv[4] = v1; pv[5] = v1;
    for (int i = 0; i < 6; ++i) {
        q[i].x = px[i];
        q[i].y = py[i];
        q[i].z = 0.0f;
        q[i].u = pu[i];
        q[i].v = pv[i];
        q[i].rgba[0] = rgba[0];
        q[i].rgba[1] = rgba[1];
        q[i].rgba[2] = rgba[2];
        q[i].rgba[3] = rgba[3];
    }
}

static void gfx_blit_backbuffer_overlay(twd_gfx_device_t *dev) {
    if (!dev || !dev->backbuffer_dirty || !dev->backbuffer || !gfx_can_hw_triangles(dev)) return;
    if (dev->width == 0u || dev->height == 0u) return;

    if (!dev->overlay_gl_tex) {
        dev->gl_gen_textures(1, &dev->overlay_gl_tex);
        dev->overlay_tex_w = 0u;
        dev->overlay_tex_h = 0u;
    }
    if (!dev->overlay_gl_tex) return;

    dev->gl_bind_texture(0x0DE1u, dev->overlay_gl_tex);
    if (dev->gl_tex_parameter_i) {
        dev->gl_tex_parameter_i(0x0DE1u, 0x2801u, 0x2601); /* LINEAR */
        dev->gl_tex_parameter_i(0x0DE1u, 0x2800u, 0x2601);
    }
    if (dev->overlay_tex_w != dev->width || dev->overlay_tex_h != dev->height || !dev->gl_tex_sub_image_2d) {
        dev->gl_tex_image_2d(0x0DE1u, 0, 0x1908, (int32_t)dev->width, (int32_t)dev->height,
                             0, 0x1908u, 0x1401u, dev->backbuffer);
        dev->overlay_tex_w = dev->width;
        dev->overlay_tex_h = dev->height;
    } else {
        dev->gl_tex_sub_image_2d(0x0DE1u, 0, 0, 0, (int32_t)dev->width, (int32_t)dev->height,
                                 0x1908u, 0x1401u, dev->backbuffer);
    }

    static const uint8_t k_white[4] = {255u, 255u, 255u, 255u};
    twd_gfx_vertex2d_t quad[6];
    gfx_fill_quad_verts(quad, 0.0f, 0.0f, (float)dev->width, (float)dev->height,
                        0.0f, 0.0f, 1.0f, 1.0f, k_white);
    gfx_hw_batch_t b;
    b.start_vert = 0u;
    b.vert_count = 6u;
    b.gl_tex = dev->overlay_gl_tex;
    b.use_z = 0u;
    memset(b._pad, 0, sizeof(b._pad));
    gfx_draw_gl_vertex_batches(dev, quad, 6u, &b, 1u);
#ifdef __ANDROID__
    if (dev->hw_overlay_blits == 0ULL) {
        uint32_t gerr = dev->gl_get_error ? dev->gl_get_error() : 0u;
        twd_log("TWD-Final", "First overlay blit: tex=%u size=%ux%u glErr=0x%x",
                dev->overlay_gl_tex, dev->width, dev->height, gerr);
    }
#endif
    dev->hw_overlay_blits++;
    dev->backbuffer_dirty = 0;
}

static void blend_pixel_rgba8(uint8_t *dst, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (a == 0u) return;
    if (a == 255u) {
        dst[0] = r;
        dst[1] = g;
        dst[2] = b;
        dst[3] = 255u;
        return;
    }
    uint32_t inv = 255u - (uint32_t)a;
    dst[0] = (uint8_t)(((uint32_t)r * (uint32_t)a + (uint32_t)dst[0] * inv) / 255u);
    dst[1] = (uint8_t)(((uint32_t)g * (uint32_t)a + (uint32_t)dst[1] * inv) / 255u);
    dst[2] = (uint8_t)(((uint32_t)b * (uint32_t)a + (uint32_t)dst[2] * inv) / 255u);
    uint32_t out_a = (uint32_t)a + ((uint32_t)dst[3] * inv) / 255u;
    dst[3] = (uint8_t)(out_a > 255u ? 255u : out_a);
}

int twd_gfx_draw_rect(
    twd_gfx_device_t *dev, int32_t dx, int32_t dy, int32_t dw, int32_t dh, const uint8_t rgba[4]) {
    if (!dev || !rgba || dw <= 0 || dh <= 0) return -1;
    if (gfx_can_hw_triangles(dev)) {
        twd_gfx_vertex2d_t q[6];
        gfx_fill_quad_verts(q, (float)dx, (float)dy, (float)(dx + dw), (float)(dy + dh),
                            0.0f, 0.0f, 0.0f, 0.0f, rgba);
        if (gfx_queue_hw_triangle(dev, NULL, &q[0], 0) != 0) return -1;
        if (gfx_queue_hw_triangle(dev, NULL, &q[3], 0) != 0) return -1;
        dev->draw_calls++;
        return 0;
    }
    if (!dev->backbuffer) return -1;
    int32_t x0 = (dx < 0) ? 0 : dx;
    int32_t y0 = (dy < 0) ? 0 : dy;
    int32_t x1 = dx + dw;
    int32_t y1 = dy + dh;
    if (x1 > (int32_t)dev->width) x1 = (int32_t)dev->width;
    if (y1 > (int32_t)dev->height) y1 = (int32_t)dev->height;
    for (int32_t y = y0; y < y1; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            uint8_t *p = dev->backbuffer + ((size_t)y * (size_t)dev->width + (size_t)x) * 4u;
            blend_pixel_rgba8(p, rgba[0], rgba[1], rgba[2], rgba[3]);
        }
    }
    dev->backbuffer_dirty = 1;
    dev->draw_calls++;
    return 0;
}

int twd_gfx_draw_line(
    twd_gfx_device_t *dev, int32_t x0, int32_t y0, int32_t x1, int32_t y1, const uint8_t rgba[4]) {
    if (!dev || !dev->backbuffer || !rgba) return -1;
    int32_t dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = (y1 >= y0) ? -(y1 - y0) : -(y0 - y1);
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;
    int32_t cx = x0;
    int32_t cy = y0;
    for (;;) {
        if (cx >= 0 && cx < (int32_t)dev->width && cy >= 0 && cy < (int32_t)dev->height) {
            uint8_t *p = dev->backbuffer + ((size_t)cy * (size_t)dev->width + (size_t)cx) * 4u;
            blend_pixel_rgba8(p, rgba[0], rgba[1], rgba[2], rgba[3]);
        }
        if (cx == x1 && cy == y1) break;
        int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            cx += sx;
        }
        if (e2 <= dx) {
            err += dx;
            cy += sy;
        }
    }
    dev->backbuffer_dirty = 1;
    dev->draw_calls++;
    return 0;
}

int twd_gfx_draw_sprite(
    twd_gfx_device_t *dev,
    const twd_gfx_texture_t *tex,
    int32_t sx, int32_t sy, int32_t sw, int32_t sh,
    int32_t dx, int32_t dy, int32_t dw, int32_t dh,
    const uint8_t rgba_tint[4]) {
    if (!dev || !tex || !tex->pixels ||
        tex->width == 0u || tex->height == 0u || dw <= 0 || dh <= 0) {
        return -1;
    }
    if (sw <= 0) sw = (int32_t)tex->width - sx;
    if (sh <= 0) sh = (int32_t)tex->height - sy;
    if (sw <= 0 || sh <= 0) return -1;

    uint8_t tr = rgba_tint ? rgba_tint[0] : 255u;
    uint8_t tg = rgba_tint ? rgba_tint[1] : 255u;
    uint8_t tb = rgba_tint ? rgba_tint[2] : 255u;
    uint8_t ta = rgba_tint ? rgba_tint[3] : 255u;

    if (gfx_can_hw_triangles(dev)) {
        static const uint8_t k_def_white[4] = {255u, 255u, 255u, 255u};
        twd_gfx_vertex2d_t q[6];
        gfx_fill_quad_verts(
            q,
            (float)dx, (float)dy, (float)(dx + dw), (float)(dy + dh),
            (float)sx / (float)tex->width, (float)sy / (float)tex->height,
            (float)(sx + sw) / (float)tex->width, (float)(sy + sh) / (float)tex->height,
            rgba_tint ? rgba_tint : k_def_white);
        if (gfx_queue_hw_triangle(dev, tex, &q[0], 0) != 0) return -1;
        if (gfx_queue_hw_triangle(dev, tex, &q[3], 0) != 0) return -1;
        dev->draw_calls++;
        return 0;
    }

    if (!dev->backbuffer) return -1;
    const uint8_t *src_px = (const uint8_t *)tex->pixels;

    int32_t x0 = (dx < 0) ? 0 : dx;
    int32_t y0 = (dy < 0) ? 0 : dy;
    int32_t x1 = dx + dw;
    int32_t y1 = dy + dh;
    if (x1 > (int32_t)dev->width) x1 = (int32_t)dev->width;
    if (y1 > (int32_t)dev->height) y1 = (int32_t)dev->height;

    for (int32_t y = y0; y < y1; ++y) {
        int32_t src_y = sy + (int32_t)(((int64_t)(y - dy) * (int64_t)sh) / (int64_t)dh);
        if (src_y < 0) src_y = 0;
        if (src_y >= (int32_t)tex->height) src_y = (int32_t)tex->height - 1;
        for (int32_t x = x0; x < x1; ++x) {
            int32_t src_x = sx + (int32_t)(((int64_t)(x - dx) * (int64_t)sw) / (int64_t)dw);
            if (src_x < 0) src_x = 0;
            if (src_x >= (int32_t)tex->width) src_x = (int32_t)tex->width - 1;
            const uint8_t *sp = src_px + (size_t)src_y * (size_t)tex->row_pitch + (size_t)src_x * 4u;
            uint8_t sr = (uint8_t)(((uint32_t)sp[0] * (uint32_t)tr) / 255u);
            uint8_t sg = (uint8_t)(((uint32_t)sp[1] * (uint32_t)tg) / 255u);
            uint8_t sb = (uint8_t)(((uint32_t)sp[2] * (uint32_t)tb) / 255u);
            uint8_t sa = (uint8_t)(((uint32_t)sp[3] * (uint32_t)ta) / 255u);
            uint8_t *dp = dev->backbuffer + ((size_t)y * (size_t)dev->width + (size_t)x) * 4u;
            blend_pixel_rgba8(dp, sr, sg, sb, sa);
        }
    }
    dev->backbuffer_dirty = 1;
    dev->draw_calls++;
    return 0;
}

int twd_gfx_draw_alpha8(
    twd_gfx_device_t *dev,
    const uint8_t *alpha,
    int32_t w, int32_t h,
    int32_t dx, int32_t dy,
    const uint8_t rgba[4]) {
    if (!dev || !dev->backbuffer || !alpha || !rgba || w <= 0 || h <= 0) {
        return -1;
    }
    int32_t x0 = (dx < 0) ? 0 : dx;
    int32_t y0 = (dy < 0) ? 0 : dy;
    int32_t x1 = dx + w;
    int32_t y1 = dy + h;
    if (x1 > (int32_t)dev->width) x1 = (int32_t)dev->width;
    if (y1 > (int32_t)dev->height) y1 = (int32_t)dev->height;
    if (x0 >= x1 || y0 >= y1) {
        dev->draw_calls++;
        return 0;
    }

    uint8_t cr = rgba[0];
    uint8_t cg = rgba[1];
    uint8_t cb = rgba[2];
    uint32_t ca = rgba[3];
    for (int32_t y = y0; y < y1; ++y) {
        const uint8_t *srow = alpha + (size_t)(y - dy) * (size_t)w + (size_t)(x0 - dx);
        uint8_t *drow = dev->backbuffer + ((size_t)y * (size_t)dev->width + (size_t)x0) * 4u;
        for (int32_t x = x0; x < x1; ++x) {
            uint8_t cov = *srow++;
            if (cov != 0u) {
                uint8_t a = (uint8_t)((ca * (uint32_t)cov) / 255u);
                blend_pixel_rgba8(drow, cr, cg, cb, a);
            }
            drow += 4u;
        }
    }
    dev->backbuffer_dirty = 1;
    dev->draw_calls++;
    return 0;
}

static uint64_t gfx_hash_alpha8(const uint8_t *alpha, int32_t w, int32_t h) {
    uint64_t hval = 14695981039346656037ULL;
    size_t len = (size_t)w * (size_t)h;
    for (size_t i = 0u; i < len; ++i) {
        hval ^= (uint64_t)alpha[i];
        hval *= 1099511628211ULL;
    }
    return hval;
}

int twd_gfx_draw_alpha8_hw(
    twd_gfx_device_t *dev,
    const uint8_t *alpha,
    int32_t w, int32_t h,
    int32_t dx, int32_t dy,
    const uint8_t rgba[4]) {
    if (!dev || !alpha || !rgba || w <= 0 || h <= 0) return -1;
    if (!gfx_can_hw_triangles(dev) || w > 256 || h > 256) {
        return twd_gfx_draw_alpha8(dev, alpha, w, h, dx, dy, rgba);
    }

    if (!dev->glyph_atlas_tex) {
        dev->glyph_atlas_tex = twd_gfx_texture_create(
            dev, (uint32_t)TWD_GLYPH_ATLAS_DIM, (uint32_t)TWD_GLYPH_ATLAS_DIM, 28u);
        if (!dev->glyph_atlas_tex) {
            return twd_gfx_draw_alpha8(dev, alpha, w, h, dx, dy, rgba);
        }
        dev->glyph_pen_x = 1;
        dev->glyph_pen_y = 1;
        dev->glyph_row_h = 0;
    }
    if (!dev->glyph_slots) {
        dev->glyph_slots = (gfx_glyph_slot_t *)calloc(TWD_GLYPH_CACHE_MAX, sizeof(gfx_glyph_slot_t));
        if (!dev->glyph_slots) {
            return twd_gfx_draw_alpha8(dev, alpha, w, h, dx, dy, rgba);
        }
        dev->glyph_slot_count = 0u;
    }

    uint64_t hval = gfx_hash_alpha8(alpha, w, h);
    const gfx_glyph_slot_t *found = NULL;
    for (uint32_t i = 0u; i < dev->glyph_slot_count; ++i) {
        const gfx_glyph_slot_t *s = &dev->glyph_slots[i];
        if (s->used && s->hash == hval && s->w == w && s->h == h) {
            found = s;
            break;
        }
    }

    if (!found) {
        if (dev->glyph_pen_x + w + 1 > TWD_GLYPH_ATLAS_DIM) {
            dev->glyph_pen_y += dev->glyph_row_h + 1;
            dev->glyph_pen_x = 1;
            dev->glyph_row_h = 0;
        }
        if (dev->glyph_slot_count >= TWD_GLYPH_CACHE_MAX ||
            dev->glyph_pen_y + h + 1 > TWD_GLYPH_ATLAS_DIM) {
            dev->glyph_slot_count = 0u;
            dev->glyph_pen_x = 1;
            dev->glyph_pen_y = 1;
            dev->glyph_row_h = 0;
        }

        size_t px_cnt = (size_t)w * (size_t)h;
        uint8_t *tmp = (uint8_t *)malloc(px_cnt * 4u);
        if (!tmp) {
            return twd_gfx_draw_alpha8(dev, alpha, w, h, dx, dy, rgba);
        }
        for (size_t i = 0u; i < px_cnt; ++i) {
            tmp[i * 4u + 0u] = 255u;
            tmp[i * 4u + 1u] = 255u;
            tmp[i * 4u + 2u] = 255u;
            tmp[i * 4u + 3u] = alpha[i];
        }

        int32_t ax = dev->glyph_pen_x;
        int32_t ay = dev->glyph_pen_y;
        uint8_t *dst_px = (uint8_t *)dev->glyph_atlas_tex->pixels;
        if (dst_px) {
            for (int32_t row = 0; row < h; ++row) {
                memcpy(dst_px + ((size_t)(ay + row) * (size_t)TWD_GLYPH_ATLAS_DIM + (size_t)ax) * 4u,
                       tmp + (size_t)row * (size_t)w * 4u,
                       (size_t)w * 4u);
            }
        }
        uint32_t glh = ensure_tex_gl_handle(dev, dev->glyph_atlas_tex);
        if (glh != 0u) {
            if (dev->gl_bind_texture && dev->gl_tex_sub_image_2d) {
                dev->gl_bind_texture(0x0DE1u, glh);
                dev->gl_tex_sub_image_2d(0x0DE1u, 0, ax, ay, w, h, 0x1908u, 0x1401u, tmp);
            } else {
                sync_gl_texture(dev->glyph_atlas_tex);
            }
        }
        free(tmp);

        gfx_glyph_slot_t *ns = &dev->glyph_slots[dev->glyph_slot_count++];
        ns->hash = hval;
        ns->ax = ax;
        ns->ay = ay;
        ns->w = w;
        ns->h = h;
        ns->used = 1u;
        dev->glyph_pen_x += w + 1;
        if (h > dev->glyph_row_h) dev->glyph_row_h = h;
        found = ns;
    }

    float inv_dim = 1.0f / (float)TWD_GLYPH_ATLAS_DIM;
    twd_gfx_vertex2d_t q[6];
    gfx_fill_quad_verts(
        q,
        (float)dx, (float)dy, (float)(dx + w), (float)(dy + h),
        (float)found->ax * inv_dim, (float)found->ay * inv_dim,
        (float)(found->ax + w) * inv_dim, (float)(found->ay + h) * inv_dim,
        rgba);
    if (gfx_queue_hw_triangle(dev, dev->glyph_atlas_tex, &q[0], 0) != 0) return -1;
    if (gfx_queue_hw_triangle(dev, dev->glyph_atlas_tex, &q[3], 0) != 0) return -1;
    dev->draw_calls++;
    return 0;
}

static float tri_edge(float ax, float ay, float bx, float by, float px, float py) {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

static uint8_t clamp_u8_f(float v) {
    if (v <= 0.0f) return 0u;
    if (v >= 255.0f) return 255u;
    return (uint8_t)(v + 0.5f);
}

static float wrap_uv_unit(float v) {
    int32_t iv = (int32_t)v;
    float frac = v - (float)iv;
    if (frac < 0.0f) frac += 1.0f;
    return frac;
}

static int gfx_draw_triangle_impl(
    twd_gfx_device_t *dev,
    const twd_gfx_texture_t *tex_or_null,
    const twd_gfx_vertex2d_t v[3],
    int use_z) {
    if (!dev || !v) return -1;
    float area = tri_edge(v[0].x, v[0].y, v[1].x, v[1].y, v[2].x, v[2].y);
    if (area > -1e-5f && area < 1e-5f) return 0;

    if (gfx_can_hw_triangles(dev)) {
        if (gfx_queue_hw_triangle(dev, tex_or_null, v, use_z) != 0) return -1;
        dev->draw_calls++;
        return 0;
    }

    if (!dev->backbuffer) return -1;
    if (use_z) {
        size_t need = (size_t)dev->width * (size_t)dev->height;
        if (!dev->depthbuffer || dev->depthbuffer_elems < need) {
            float *zb = (float *)malloc(need * sizeof(float));
            if (!zb) return -1;
            for (size_t zi = 0u; zi < need; ++zi) zb[zi] = 1e30f;
            free(dev->depthbuffer);
            dev->depthbuffer = zb;
            dev->depthbuffer_elems = need;
        }
    }

    float minx = v[0].x, maxx = v[0].x;
    float miny = v[0].y, maxy = v[0].y;
    for (int k = 1; k < 3; ++k) {
        if (v[k].x < minx) minx = v[k].x;
        if (v[k].x > maxx) maxx = v[k].x;
        if (v[k].y < miny) miny = v[k].y;
        if (v[k].y > maxy) maxy = v[k].y;
    }

    int32_t ix0 = (int32_t)minx - 1;
    int32_t iy0 = (int32_t)miny - 1;
    int32_t ix1 = (int32_t)maxx + 1;
    int32_t iy1 = (int32_t)maxy + 1;
    if (ix0 < 0) ix0 = 0;
    if (iy0 < 0) iy0 = 0;
    if (ix1 >= (int32_t)dev->width) ix1 = (int32_t)dev->width - 1;
    if (iy1 >= (int32_t)dev->height) iy1 = (int32_t)dev->height - 1;
    if (ix0 > ix1 || iy0 > iy1) return 0;

    float inv_area = 1.0f / area;
    const uint8_t *src_px = (tex_or_null && tex_or_null->pixels &&
                             tex_or_null->width > 0u && tex_or_null->height > 0u)
        ? (const uint8_t *)tex_or_null->pixels : NULL;

    for (int32_t y = iy0; y <= iy1; ++y) {
        float py = (float)y + 0.5f;
        for (int32_t x = ix0; x <= ix1; ++x) {
            float px = (float)x + 0.5f;
            float w0 = tri_edge(v[1].x, v[1].y, v[2].x, v[2].y, px, py) * inv_area;
            float w1 = tri_edge(v[2].x, v[2].y, v[0].x, v[0].y, px, py) * inv_area;
            float w2 = 1.0f - w0 - w1;
            if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;

            size_t pidx = (size_t)y * (size_t)dev->width + (size_t)x;
            float pz = 0.0f;
            if (use_z) {
                pz = w0 * v[0].z + w1 * v[1].z + w2 * v[2].z;
                if (pz <= 0.0f || pz >= dev->depthbuffer[pidx]) continue;
            }

            uint8_t cr = clamp_u8_f(w0 * (float)v[0].rgba[0] + w1 * (float)v[1].rgba[0] + w2 * (float)v[2].rgba[0]);
            uint8_t cg = clamp_u8_f(w0 * (float)v[0].rgba[1] + w1 * (float)v[1].rgba[1] + w2 * (float)v[2].rgba[1]);
            uint8_t cb = clamp_u8_f(w0 * (float)v[0].rgba[2] + w1 * (float)v[1].rgba[2] + w2 * (float)v[2].rgba[2]);
            uint8_t ca = clamp_u8_f(w0 * (float)v[0].rgba[3] + w1 * (float)v[1].rgba[3] + w2 * (float)v[2].rgba[3]);

            if (src_px) {
                float uu = wrap_uv_unit(w0 * v[0].u + w1 * v[1].u + w2 * v[2].u);
                float vv = wrap_uv_unit(w0 * v[0].v + w1 * v[1].v + w2 * v[2].v);
                uint32_t tx = (uint32_t)(uu * (float)tex_or_null->width);
                uint32_t ty = (uint32_t)(vv * (float)tex_or_null->height);
                if (tx >= tex_or_null->width) tx = tex_or_null->width - 1u;
                if (ty >= tex_or_null->height) ty = tex_or_null->height - 1u;
                const uint8_t *sp = src_px + (size_t)ty * (size_t)tex_or_null->row_pitch + (size_t)tx * 4u;
                cr = (uint8_t)(((uint32_t)cr * (uint32_t)sp[0]) / 255u);
                cg = (uint8_t)(((uint32_t)cg * (uint32_t)sp[1]) / 255u);
                cb = (uint8_t)(((uint32_t)cb * (uint32_t)sp[2]) / 255u);
                ca = (uint8_t)(((uint32_t)ca * (uint32_t)sp[3]) / 255u);
            }
            if (use_z && ca > 0u) {
                dev->depthbuffer[pidx] = pz;
            }
            blend_pixel_rgba8(dev->backbuffer + pidx * 4u, cr, cg, cb, ca);
        }
    }
    dev->backbuffer_dirty = 1;
    dev->draw_calls++;
    return 0;
}

int twd_gfx_draw_triangle(
    twd_gfx_device_t *dev,
    const twd_gfx_texture_t *tex_or_null,
    const twd_gfx_vertex2d_t v[3]) {
    return gfx_draw_triangle_impl(dev, tex_or_null, v, 0);
}

int twd_gfx_draw_triangle_z(
    twd_gfx_device_t *dev,
    const twd_gfx_texture_t *tex_or_null,
    const twd_gfx_vertex2d_t v[3]) {
    return gfx_draw_triangle_impl(dev, tex_or_null, v, 1);
}

void twd_gfx_set_viewport(
    twd_gfx_device_t *dev, float x, float y, float w, float h, float min_d, float max_d) {
    if (!dev) return;
    dev->viewport.top_left_x = x;
    dev->viewport.top_left_y = y;
    dev->viewport.width = w;
    dev->viewport.height = h;
    dev->viewport.min_depth = min_d;
    dev->viewport.max_depth = max_d;
    if (dev->gl_viewport && gfx_is_gl_active(dev)) {
        dev->gl_viewport((int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h);
    }
}

static uint32_t d3d_topo_to_gl_mode(uint32_t topo) {
    if (topo == 1u) return 0x0000u; /* POINTLIST -> GL_POINTS */
    if (topo == 2u) return 0x0001u; /* LINELIST -> GL_LINES */
    if (topo == 3u) return 0x0003u; /* LINESTRIP -> GL_LINE_STRIP */
    if (topo == 5u) return 0x0005u; /* TRIANGLESTRIP -> GL_TRIANGLE_STRIP */
    return 0x0004u;                 /* TRIANGLELIST -> GL_TRIANGLES */
}

static void bind_gl_pipeline(twd_gfx_device_t *dev) {
    if (!dev || !gfx_is_gl_active(dev)) return;
    if (dev->bound_vs_hash && dev->bound_ps_hash &&
        (dev->bound_vs_hash != dev->linked_vs_hash || dev->bound_ps_hash != dev->linked_ps_hash) &&
        dev->gl_create_program && dev->gl_attach_shader && dev->gl_link_program &&
        dev->gl_create_shader && dev->gl_delete_shader) {
        twd_shader_cache_entry_t vs_ent, ps_ent;
        if (twd_shader_cache_lookup(dev->shader_cache, dev->bound_vs_hash, &vs_ent) &&
            twd_shader_cache_lookup(dev->shader_cache, dev->bound_ps_hash, &ps_ent) &&
            vs_ent.glsl_source && ps_ent.glsl_source) {
            uint32_t vs_gl = twd_gfx_gl_compile_glsl(dev, TWD_SHADER_STAGE_VS, vs_ent.glsl_source);
            uint32_t ps_gl = twd_gfx_gl_compile_glsl(dev, TWD_SHADER_STAGE_PS, ps_ent.glsl_source);
            if (vs_gl && ps_gl) {
                uint32_t prog = dev->gl_create_program();
                if (prog) {
                    dev->gl_attach_shader(prog, vs_gl);
                    dev->gl_attach_shader(prog, ps_gl);
                    dev->gl_link_program(prog);
                    if (dev->gl_active_program && dev->gl_delete_program) {
                        dev->gl_delete_program(dev->gl_active_program);
                    }
                    dev->gl_active_program = prog;
                    dev->linked_vs_hash = dev->bound_vs_hash;
                    dev->linked_ps_hash = dev->bound_ps_hash;
                }
            }
            if (vs_gl) dev->gl_delete_shader(vs_gl);
            if (ps_gl) dev->gl_delete_shader(ps_gl);
        }
    }
    if (dev->gl_active_program && dev->gl_use_program) {
        dev->gl_use_program(dev->gl_active_program);
    }
    if (dev->gl_bind_buffer) {
        if (dev->bound_vb_gl) dev->gl_bind_buffer(0x8892u, dev->bound_vb_gl);
        if (dev->bound_ib_gl) dev->gl_bind_buffer(0x8893u, dev->bound_ib_gl);
    }
    if (dev->gl_bind_texture && dev->bound_ps_srv_gl[0]) {
        if (dev->gl_active_texture) dev->gl_active_texture(0x84C0u); /* GL_TEXTURE0 */
        dev->gl_bind_texture(0x0DE1u, dev->bound_ps_srv_gl[0]);
    }
}

void twd_gfx_draw(twd_gfx_device_t *dev, uint32_t vertex_count, uint32_t start_vertex) {
    if (!dev) return;
    bind_gl_pipeline(dev);
    if (dev->gl_draw_arrays && gfx_is_gl_active(dev)) {
        dev->gl_draw_arrays(d3d_topo_to_gl_mode(dev->topology), (int32_t)start_vertex, (int32_t)vertex_count);
    }
    dev->draw_calls++;
}

void twd_gfx_draw_indexed(
    twd_gfx_device_t *dev, uint32_t index_count, uint32_t start_index, int32_t base_vertex) {
    (void)base_vertex;
    if (!dev) return;
    bind_gl_pipeline(dev);
    if (dev->gl_draw_elements && gfx_is_gl_active(dev)) {
        const void *off_ptr = (const void *)(uintptr_t)((size_t)start_index * sizeof(uint16_t));
        dev->gl_draw_elements(d3d_topo_to_gl_mode(dev->topology), (int32_t)index_count, 0x1403u, off_ptr);
    }
    dev->draw_calls++;
}

int twd_gfx_present(twd_gfx_device_t *dev, uint32_t sync_interval) {
    (void)sync_interval;
    if (!dev) return -1;
    gfx_sync_android_egl_surface(dev);
    gfx_flush_hw_triangles(dev);
    gfx_blit_backbuffer_overlay(dev);
    if (dev->custom_swap_buffers) {
        (void)dev->custom_swap_buffers(dev->custom_swap_user);
    } else if (dev->egl_display && dev->egl_surface && dev->egl_swap_buffers) {
        dev->egl_swap_buffers(dev->egl_display, dev->egl_surface);
#ifdef _WIN32
    } else if (dev->win_hdc && dev->gdi_swap_buffers) {
        (void)dev->gdi_swap_buffers(dev->win_hdc);
#endif
    }
    dev->frame_index++;
    return 0;
}

/* ---------- Binary-Compatible D3D11 / DXGI COM Shim ---------- */

#define TWD_OBJ_MAGIC 0x44334431u
#define TWD_KIND_DEVICE   1u
#define TWD_KIND_CONTEXT  2u
#define TWD_KIND_SWAP     3u
#define TWD_KIND_BUFFER      4u
#define TWD_KIND_TEX2D       5u
#define TWD_KIND_VIEW        6u
#define TWD_KIND_GENERIC     7u
#define TWD_KIND_DXGI_DEV    8u
#define TWD_KIND_DXGI_ADAPT  9u
#define TWD_KIND_SHADER      10u

typedef struct shim_com_obj {
    const void *const *lpVtbl;
    uint32_t magic;
    uint32_t kind;
    int32_t refcount;
    twd_gfx_device_t *gfx;
    twd_gfx_buffer_t *buf;
    twd_gfx_texture_t *tex;
    uint64_t shader_hash;
    uint32_t shader_stage;
    struct shim_com_obj *parent;
} shim_com_obj_t;

typedef const void *twd_vfn_t;

static twd_vfn_t g_dev_vtbl[43];
static twd_vfn_t g_ctx_vtbl[115];
static twd_vfn_t g_swap_vtbl[18];
static twd_vfn_t g_child_vtbl[16];
static twd_vfn_t g_dxgi_dev_vtbl[12];
static twd_vfn_t g_dxgi_adapter_vtbl[11];
static int g_vtbls_init = 0;

static const uint8_t k_iid_dxgi_device[16] = {
    0xfa, 0x77, 0xec, 0x54, 0x77, 0x13, 0xe6, 0x44,
    0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x82, 0xc0, 0x12
};

static shim_com_obj_t *alloc_shim_obj(
    const void *const *vtbl, uint32_t kind, twd_gfx_device_t *gfx, shim_com_obj_t *parent) {
    shim_com_obj_t *o = (shim_com_obj_t *)calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->lpVtbl = vtbl;
    o->magic = TWD_OBJ_MAGIC;
    o->kind = kind;
    o->refcount = 1;
    o->gfx = gfx;
    if (gfx) gfx->refs++;
    o->parent = parent;
    return o;
}

static int32_t shim_query_interface(void *self, const void *riid, void **ppv) {
    if (!self || !ppv) return (int32_t)0x80070057u; /* E_INVALIDARG */
    shim_com_obj_t *o = (shim_com_obj_t *)self;
    if (riid && o->kind == TWD_KIND_DEVICE &&
        memcmp(riid, k_iid_dxgi_device, sizeof(k_iid_dxgi_device)) == 0) {
        shim_com_obj_t *dxgi = alloc_shim_obj(g_dxgi_dev_vtbl, TWD_KIND_DXGI_DEV, o->gfx, NULL);
        if (!dxgi) return (int32_t)0x8007000Eu;
        *ppv = dxgi;
        return 0;
    }
    o->refcount++;
    *ppv = self;
    return 0; /* S_OK */
}

static uint32_t shim_add_ref(void *self) {
    if (!self) return 0u;
    shim_com_obj_t *o = (shim_com_obj_t *)self;
    return (uint32_t)(++o->refcount);
}

static uint32_t shim_release(void *self) {
    if (!self) return 0u;
    shim_com_obj_t *o = (shim_com_obj_t *)self;
    int32_t rc = --o->refcount;
    if (rc > 0) return (uint32_t)rc;
    if (o->kind == TWD_KIND_BUFFER && o->buf) {
        twd_gfx_buffer_destroy(o->buf);
    } else if (o->kind == TWD_KIND_TEX2D && o->tex) {
        twd_gfx_texture_destroy(o->tex);
    } else if ((o->kind == TWD_KIND_DEVICE || o->kind == TWD_KIND_VIEW) && o->parent) {
        shim_release(o->parent);
    }
    if (o->gfx) {
        twd_gfx_device_destroy(o->gfx);
    }
    o->magic = 0u;
    free(o);
    return 0u;
}

static void shim_noop_void(void *self) {
    (void)self;
}

static int32_t shim_noop_ok(void *self) {
    (void)self;
    return 0;
}

static uint32_t shim_dev_get_feature_level(void *self) {
    (void)self;
    return TWD_D3D11_FEATURE_LEVEL_11_0;
}

static void shim_dev_get_immediate_context(void *self, void **pp_ctx) {
    if (!pp_ctx) return;
    *pp_ctx = NULL;
    shim_com_obj_t *dev = (shim_com_obj_t *)self;
    if (!dev || dev->magic != TWD_OBJ_MAGIC) return;
    if (dev->parent) {
        shim_add_ref(dev->parent);
        *pp_ctx = dev->parent;
    }
}

static int32_t shim_dev_create_buffer(
    void *self, const twd_d3d11_buffer_desc_t *desc,
    const twd_d3d11_subresource_data_t *init_data, void **pp_buf) {
    shim_com_obj_t *dev = (shim_com_obj_t *)self;
    if (!dev || !desc) return (int32_t)0x80070057u;
    uint32_t kind = (desc->bind_flags & 4u) ? TWD_GFX_BUF_CONSTANT :
                    (desc->bind_flags & 2u) ? TWD_GFX_BUF_INDEX : TWD_GFX_BUF_VERTEX;
    twd_gfx_buffer_t *gb = twd_gfx_buffer_create(
        dev->gfx, kind, desc->byte_width ? desc->byte_width : 64u,
        init_data ? init_data->sys_mem : NULL);
    if (!gb) return (int32_t)0x8007000Eu; /* E_OUTOFMEMORY */
    if (pp_buf) {
        shim_com_obj_t *bo = alloc_shim_obj(g_child_vtbl, TWD_KIND_BUFFER, dev->gfx, NULL);
        if (!bo) {
            twd_gfx_buffer_destroy(gb);
            return (int32_t)0x8007000Eu;
        }
        bo->buf = gb;
        *pp_buf = bo;
    } else {
        twd_gfx_buffer_destroy(gb);
    }
    return 0;
}

static int32_t shim_dev_create_tex2d(
    void *self, const twd_d3d11_tex2d_desc_t *desc,
    const twd_d3d11_subresource_data_t *init_data, void **pp_tex) {
    shim_com_obj_t *dev = (shim_com_obj_t *)self;
    if (!dev || !desc) return (int32_t)0x80070057u;
    twd_gfx_texture_t *gt = twd_gfx_texture_create(
        dev->gfx, desc->width ? desc->width : 1u, desc->height ? desc->height : 1u, desc->format);
    if (!gt) return (int32_t)0x8007000Eu;
    if (init_data && init_data->sys_mem && gt->pixels) {
        size_t copy_bytes = gt->byte_size;
        if (init_data->sys_mem_pitch > 0u && init_data->sys_mem_pitch < gt->row_pitch) {
            copy_bytes = (size_t)init_data->sys_mem_pitch * (size_t)gt->height;
        }
        if (copy_bytes > gt->byte_size) copy_bytes = gt->byte_size;
        memcpy(gt->pixels, init_data->sys_mem, copy_bytes);
        sync_gl_texture(gt);
    }
    if (pp_tex) {
        shim_com_obj_t *to = alloc_shim_obj(g_child_vtbl, TWD_KIND_TEX2D, dev->gfx, NULL);
        if (!to) {
            twd_gfx_texture_destroy(gt);
            return (int32_t)0x8007000Eu;
        }
        to->tex = gt;
        *pp_tex = to;
    } else {
        twd_gfx_texture_destroy(gt);
    }
    return 0;
}

static int32_t shim_dev_create_srv(
    void *self, void *resource, const void *desc, void **pp_out) {
    (void)desc;
    shim_com_obj_t *dev = (shim_com_obj_t *)self;
    if (!dev) return (int32_t)0x80070057u;
    if (pp_out) {
        shim_com_obj_t *res = (shim_com_obj_t *)resource;
        shim_com_obj_t *parent_ref = (res && res->magic == TWD_OBJ_MAGIC) ? res : NULL;
        shim_com_obj_t *o = alloc_shim_obj(g_child_vtbl, TWD_KIND_VIEW, dev->gfx, parent_ref);
        if (!o) return (int32_t)0x8007000Eu;
        if (parent_ref) {
            shim_add_ref(parent_ref);
            o->tex = parent_ref->tex;
            o->buf = parent_ref->buf;
        }
        *pp_out = o;
    }
    return 0;
}

static int32_t shim_dev_create_generic_obj(void *self, const void *a, const void *b, void **pp_out) {
    (void)a;
    (void)b;
    shim_com_obj_t *dev = (shim_com_obj_t *)self;
    if (!dev) return (int32_t)0x80070057u;
    if (pp_out) {
        shim_com_obj_t *o = alloc_shim_obj(g_child_vtbl, TWD_KIND_VIEW, dev->gfx, NULL);
        if (!o) return (int32_t)0x8007000Eu;
        *pp_out = o;
    }
    return 0;
}

static int32_t shim_dev_create_shader_stage(
    void *self, const void *bytecode, size_t len, const void *linkage,
    uint32_t stage, void **pp_out) {
    (void)linkage;
    shim_com_obj_t *dev = (shim_com_obj_t *)self;
    if (!dev || !dev->gfx) return (int32_t)0x80070057u;
    uint64_t sh_hash = 0ULL;
    if (dev->gfx->shader_cache) {
        twd_shader_cache_register_dxbc(dev->gfx->shader_cache, bytecode, len, stage, &sh_hash);
    }
    if (pp_out) {
        shim_com_obj_t *o = alloc_shim_obj(g_child_vtbl, TWD_KIND_SHADER, dev->gfx, NULL);
        if (!o) return (int32_t)0x8007000Eu;
        o->shader_hash = sh_hash;
        o->shader_stage = stage;
        *pp_out = o;
    }
    return 0;
}

static int32_t shim_dev_create_vs(
    void *self, const void *bytecode, size_t len, const void *linkage, void **pp_out) {
    return shim_dev_create_shader_stage(self, bytecode, len, linkage, TWD_SHADER_STAGE_VS, pp_out);
}

static int32_t shim_dev_create_ps(
    void *self, const void *bytecode, size_t len, const void *linkage, void **pp_out) {
    return shim_dev_create_shader_stage(self, bytecode, len, linkage, TWD_SHADER_STAGE_PS, pp_out);
}

static int32_t shim_dev_create_input_layout(
    void *self, const void *descs, uint32_t num, const void *bc, size_t bc_len, void **pp_out) {
    (void)descs;
    (void)num;
    (void)bc;
    (void)bc_len;
    return shim_dev_create_generic_obj(self, NULL, NULL, pp_out);
}

static void shim_ctx_draw_indexed(
    void *self, uint32_t idx_count, uint32_t start_idx, int32_t base_vtx) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) twd_gfx_draw_indexed(ctx->gfx, idx_count, start_idx, base_vtx);
}

static void shim_ctx_draw(void *self, uint32_t vtx_count, uint32_t start_vtx) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) twd_gfx_draw(ctx->gfx, vtx_count, start_vtx);
}

static void shim_ctx_rs_set_viewports(
    void *self, uint32_t num, const twd_d3d11_viewport_t *vps) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx && num > 0u && vps) {
        twd_gfx_set_viewport(ctx->gfx, vps[0].top_left_x, vps[0].top_left_y,
                             vps[0].width, vps[0].height, vps[0].min_depth, vps[0].max_depth);
    }
}

static void shim_ctx_clear_rtv(void *self, void *rtv, const float rgba[4]) {
    (void)rtv;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) twd_gfx_clear(ctx->gfx, rgba, 1.0f, 0u);
}

static void shim_ctx_clear_dsv(
    void *self, void *dsv, uint32_t flags, float depth, uint8_t stencil) {
    (void)dsv;
    (void)flags;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) twd_gfx_clear(ctx->gfx, NULL, depth, stencil);
}

static int32_t shim_ctx_map(
    void *self, void *resource, uint32_t subresource, uint32_t map_type,
    uint32_t map_flags, twd_d3d11_mapped_subresource_t *mapped) {
    (void)subresource;
    (void)map_type;
    (void)map_flags;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    shim_com_obj_t *res = (shim_com_obj_t *)resource;
    if (!ctx || !res || res->magic != TWD_OBJ_MAGIC || !mapped) {
        return (int32_t)0x80070057u;
    }
    memset(mapped, 0, sizeof(*mapped));
    if (res->kind == TWD_KIND_BUFFER && res->buf) {
        mapped->data = res->buf->staging;
        mapped->row_pitch = (uint32_t)res->buf->byte_size;
        mapped->depth_pitch = mapped->row_pitch;
    } else if (res->kind == TWD_KIND_TEX2D && res->tex) {
        mapped->data = res->tex->pixels;
        mapped->row_pitch = res->tex->row_pitch;
        mapped->depth_pitch = (uint32_t)res->tex->byte_size;
    } else {
        return (int32_t)0x80070057u;
    }
    if (ctx->gfx) ctx->gfx->map_calls++;
    return 0;
}

static void shim_ctx_unmap(void *self, void *resource, uint32_t subresource) {
    (void)self;
    (void)subresource;
    shim_com_obj_t *res = (shim_com_obj_t *)resource;
    if (!res || res->magic != TWD_OBJ_MAGIC) return;
    if (res->kind == TWD_KIND_BUFFER && res->buf) sync_gl_buffer(res->buf);
    else if (res->kind == TWD_KIND_TEX2D && res->tex) sync_gl_texture(res->tex);
}

static void shim_ctx_update_subresource(
    void *self, void *dst_resource, uint32_t dst_subresource,
    const twd_d3d11_box_t *dst_box, const void *src_data,
    uint32_t src_row_pitch, uint32_t src_depth_pitch) {
    (void)dst_subresource;
    (void)dst_box;
    (void)src_depth_pitch;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    shim_com_obj_t *res = (shim_com_obj_t *)dst_resource;
    if (!ctx || !res || res->magic != TWD_OBJ_MAGIC || !src_data) return;
    if (res->kind == TWD_KIND_BUFFER && res->buf) {
        size_t n = (src_row_pitch > 0u && (size_t)src_row_pitch < res->buf->byte_size)
                   ? (size_t)src_row_pitch : res->buf->byte_size;
        memcpy(res->buf->staging, src_data, n);
    } else if (res->kind == TWD_KIND_TEX2D && res->tex && res->tex->pixels) {
        uint32_t row_bytes = src_row_pitch ? src_row_pitch : res->tex->row_pitch;
        if (row_bytes > res->tex->row_pitch) row_bytes = res->tex->row_pitch;
        for (uint32_t y = 0; y < res->tex->height; y++) {
            memcpy((uint8_t *)res->tex->pixels + (size_t)y * res->tex->row_pitch,
                   (const uint8_t *)src_data + (size_t)y * (src_row_pitch ? src_row_pitch : res->tex->row_pitch),
                   row_bytes);
        }
        sync_gl_texture(res->tex);
    } else if (res->kind == TWD_KIND_BUFFER && res->buf) {
        sync_gl_buffer(res->buf);
    }
    if (ctx->gfx) ctx->gfx->update_calls++;
}

static void shim_ctx_copy_resource(void *self, void *dst_resource, void *src_resource) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    shim_com_obj_t *dst = (shim_com_obj_t *)dst_resource;
    shim_com_obj_t *src = (shim_com_obj_t *)src_resource;
    if (!dst || !src || dst->magic != TWD_OBJ_MAGIC || src->magic != TWD_OBJ_MAGIC) return;
    if (dst->kind == TWD_KIND_BUFFER && src->kind == TWD_KIND_BUFFER && dst->buf && src->buf) {
        size_t n = (dst->buf->byte_size < src->buf->byte_size) ? dst->buf->byte_size : src->buf->byte_size;
        memcpy(dst->buf->staging, src->buf->staging, n);
    } else if (dst->kind == TWD_KIND_TEX2D && src->kind == TWD_KIND_TEX2D &&
               dst->tex && src->tex && dst->tex->pixels && src->tex->pixels) {
        size_t n = (dst->tex->byte_size < src->tex->byte_size) ? dst->tex->byte_size : src->tex->byte_size;
        memcpy(dst->tex->pixels, src->tex->pixels, n);
    }
    if (ctx && ctx->gfx) ctx->gfx->update_calls++;
}

static void shim_ctx_ps_set_shader_resources(
    void *self, uint32_t start_slot, uint32_t num_views, void *const *srvs) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (!ctx || !ctx->gfx || start_slot >= 8u) return;
    for (uint32_t i = 0u; i < num_views && (start_slot + i) < 8u; ++i) {
        void *v = srvs ? srvs[i] : NULL;
        ctx->gfx->bound_ps_srvs[start_slot + i] = v;
        shim_com_obj_t *vo = (shim_com_obj_t *)v;
        ctx->gfx->bound_ps_srv_gl[start_slot + i] =
            (vo && vo->magic == TWD_OBJ_MAGIC && vo->tex) ? vo->tex->gl_handle : 0u;
    }
}

static void shim_ctx_vs_set_constant_buffers(
    void *self, uint32_t start_slot, uint32_t num_bufs, void *const *bufs) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (!ctx || !ctx->gfx || start_slot >= 8u) return;
    for (uint32_t i = 0u; i < num_bufs && (start_slot + i) < 8u; ++i) {
        ctx->gfx->bound_vs_cbs[start_slot + i] = bufs ? bufs[i] : NULL;
    }
}

static void shim_ctx_ps_set_constant_buffers(
    void *self, uint32_t start_slot, uint32_t num_bufs, void *const *bufs) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (!ctx || !ctx->gfx || start_slot >= 8u) return;
    for (uint32_t i = 0u; i < num_bufs && (start_slot + i) < 8u; ++i) {
        ctx->gfx->bound_ps_cbs[start_slot + i] = bufs ? bufs[i] : NULL;
    }
}

static void shim_ctx_ps_set_shader(void *self, void *ps, const void *const *cls, uint32_t num) {
    (void)cls;
    (void)num;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) {
        ctx->gfx->bound_ps = ps;
        shim_com_obj_t *so = (shim_com_obj_t *)ps;
        ctx->gfx->bound_ps_hash = (so && so->magic == TWD_OBJ_MAGIC) ? so->shader_hash : 0ULL;
    }
}

static void shim_ctx_vs_set_shader(void *self, void *vs, const void *const *cls, uint32_t num) {
    (void)cls;
    (void)num;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) {
        ctx->gfx->bound_vs = vs;
        shim_com_obj_t *so = (shim_com_obj_t *)vs;
        ctx->gfx->bound_vs_hash = (so && so->magic == TWD_OBJ_MAGIC) ? so->shader_hash : 0ULL;
    }
}

static void shim_ctx_ia_set_input_layout(void *self, void *layout) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) ctx->gfx->bound_input_layout = layout;
}

static void shim_ctx_ia_set_vertex_buffers(
    void *self, uint32_t start, uint32_t num, void *const *vbs, const uint32_t *strides, const uint32_t *offsets) {
    (void)start;
    (void)strides;
    (void)offsets;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx && num > 0u && vbs) {
        ctx->gfx->bound_vb = vbs[0];
        shim_com_obj_t *bo = (shim_com_obj_t *)vbs[0];
        ctx->gfx->bound_vb_gl = (bo && bo->magic == TWD_OBJ_MAGIC && bo->buf) ? bo->buf->gl_handle : 0u;
    }
}

static void shim_ctx_ia_set_index_buffer(void *self, void *ib, uint32_t fmt, uint32_t offset) {
    (void)fmt;
    (void)offset;
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) {
        ctx->gfx->bound_ib = ib;
        shim_com_obj_t *bo = (shim_com_obj_t *)ib;
        ctx->gfx->bound_ib_gl = (bo && bo->magic == TWD_OBJ_MAGIC && bo->buf) ? bo->buf->gl_handle : 0u;
    }
}

static void shim_ctx_ia_set_primitive_topology(void *self, uint32_t topology) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx) ctx->gfx->topology = topology;
}

static void shim_ctx_om_set_render_targets(
    void *self, uint32_t num_views, void *const *rtvs, void *dsv) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (!ctx || !ctx->gfx) return;
    uint32_t n = (num_views > 8u) ? 8u : num_views;
    ctx->gfx->bound_rtv_count = n;
    for (uint32_t i = 0; i < n; i++) {
        ctx->gfx->bound_rtvs[i] = rtvs ? rtvs[i] : NULL;
    }
    ctx->gfx->bound_dsv = dsv;
}

static void shim_ctx_rs_set_scissor_rects(
    void *self, uint32_t num, const twd_d3d11_rect_t *rects) {
    shim_com_obj_t *ctx = (shim_com_obj_t *)self;
    if (ctx && ctx->gfx && num > 0u && rects) {
        ctx->gfx->scissor = rects[0];
    }
}

static int32_t shim_swap_present(void *self, uint32_t sync_interval, uint32_t flags) {
    (void)flags;
    shim_com_obj_t *sw = (shim_com_obj_t *)self;
    if (!sw || !sw->gfx) return (int32_t)0x80070057u;
    return (twd_gfx_present(sw->gfx, sync_interval) == 0) ? 0 : (int32_t)0x80004005u;
}

static int32_t shim_swap_get_buffer(void *self, uint32_t buffer, const void *riid, void **pp_surface) {
    (void)buffer;
    (void)riid;
    shim_com_obj_t *sw = (shim_com_obj_t *)self;
    if (!sw || !sw->gfx || !pp_surface) return (int32_t)0x80070057u;
    twd_gfx_texture_t *bb = twd_gfx_texture_create(sw->gfx, sw->gfx->width, sw->gfx->height, 28u);
    if (!bb) return (int32_t)0x8007000Eu;
    shim_com_obj_t *to = alloc_shim_obj(g_child_vtbl, TWD_KIND_TEX2D, sw->gfx, NULL);
    if (!to) {
        twd_gfx_texture_destroy(bb);
        return (int32_t)0x8007000Eu;
    }
    to->tex = bb;
    *pp_surface = to;
    return 0;
}

static int32_t shim_swap_resize_buffers(
    void *self, uint32_t count, uint32_t width, uint32_t height, uint32_t fmt, uint32_t flags) {
    (void)count;
    (void)fmt;
    (void)flags;
    shim_com_obj_t *sw = (shim_com_obj_t *)self;
    if (!sw || !sw->gfx) return (int32_t)0x80070057u;
    return (twd_gfx_resize(sw->gfx, width ? width : 1280u, height ? height : 720u) == 0)
           ? 0 : (int32_t)0x80070057u;
}

static int32_t shim_dxgi_get_adapter(void *self, void **pp_adapter) {
    shim_com_obj_t *dx = (shim_com_obj_t *)self;
    if (!dx || !pp_adapter) return (int32_t)0x80070057u;
    shim_com_obj_t *ad = alloc_shim_obj(g_dxgi_adapter_vtbl, TWD_KIND_DXGI_ADAPT, dx->gfx, NULL);
    if (!ad) return (int32_t)0x8007000Eu;
    *pp_adapter = ad;
    return 0;
}

static int32_t shim_dxgi_adapter_get_desc1(void *self, twd_dxgi_adapter_desc1_t *desc) {
    (void)self;
    if (!desc) return (int32_t)0x80070057u;
    memset(desc, 0, sizeof(*desc));
    twd_utf8_to_utf16("TWD-Final Vulkan/GLES", -1, desc->description, 128);
    desc->vendor_id = 0x13B5u;
    desc->device_id = 0x5457u;
    desc->dedicated_video_mem = 2ULL * 1024ULL * 1024ULL * 1024ULL;
    desc->shared_system_mem = 2ULL * 1024ULL * 1024ULL * 1024ULL;
    return 0;
}

static void init_shim_vtbls(void) {
    if (g_vtbls_init) return;
    size_t i;
    for (i = 0; i < sizeof(g_child_vtbl) / sizeof(g_child_vtbl[0]); i++) {
        g_child_vtbl[i] = (twd_vfn_t)&shim_noop_ok;
    }
    g_child_vtbl[0] = (twd_vfn_t)&shim_query_interface;
    g_child_vtbl[1] = (twd_vfn_t)&shim_add_ref;
    g_child_vtbl[2] = (twd_vfn_t)&shim_release;

    for (i = 0; i < sizeof(g_dev_vtbl) / sizeof(g_dev_vtbl[0]); i++) {
        g_dev_vtbl[i] = (twd_vfn_t)&shim_noop_ok;
    }
    g_dev_vtbl[0]  = (twd_vfn_t)&shim_query_interface;
    g_dev_vtbl[1]  = (twd_vfn_t)&shim_add_ref;
    g_dev_vtbl[2]  = (twd_vfn_t)&shim_release;
    g_dev_vtbl[3]  = (twd_vfn_t)&shim_dev_create_buffer;
    g_dev_vtbl[5]  = (twd_vfn_t)&shim_dev_create_tex2d;
    g_dev_vtbl[7]  = (twd_vfn_t)&shim_dev_create_srv;         /* CreateShaderResourceView */
    g_dev_vtbl[9]  = (twd_vfn_t)&shim_dev_create_generic_obj; /* CreateRenderTargetView */
    g_dev_vtbl[10] = (twd_vfn_t)&shim_dev_create_generic_obj; /* CreateDepthStencilView */
    g_dev_vtbl[11] = (twd_vfn_t)&shim_dev_create_input_layout;
    g_dev_vtbl[12] = (twd_vfn_t)&shim_dev_create_vs;           /* CreateVertexShader */
    g_dev_vtbl[15] = (twd_vfn_t)&shim_dev_create_ps;           /* CreatePixelShader */
    g_dev_vtbl[20] = (twd_vfn_t)&shim_dev_create_generic_obj; /* CreateBlendState */
    g_dev_vtbl[21] = (twd_vfn_t)&shim_dev_create_generic_obj; /* CreateDepthStencilState */
    g_dev_vtbl[22] = (twd_vfn_t)&shim_dev_create_generic_obj; /* CreateRasterizerState */
    g_dev_vtbl[23] = (twd_vfn_t)&shim_dev_create_generic_obj; /* CreateSamplerState */
    g_dev_vtbl[37] = (twd_vfn_t)&shim_dev_get_feature_level;
    g_dev_vtbl[40] = (twd_vfn_t)&shim_dev_get_immediate_context;

    for (i = 0; i < sizeof(g_ctx_vtbl) / sizeof(g_ctx_vtbl[0]); i++) {
        g_ctx_vtbl[i] = (twd_vfn_t)&shim_noop_void;
    }
    g_ctx_vtbl[0]  = (twd_vfn_t)&shim_query_interface;
    g_ctx_vtbl[1]  = (twd_vfn_t)&shim_add_ref;
    g_ctx_vtbl[2]  = (twd_vfn_t)&shim_release;
    g_ctx_vtbl[7]  = (twd_vfn_t)&shim_ctx_vs_set_constant_buffers;
    g_ctx_vtbl[8]  = (twd_vfn_t)&shim_ctx_ps_set_shader_resources;
    g_ctx_vtbl[9]  = (twd_vfn_t)&shim_ctx_ps_set_shader;
    g_ctx_vtbl[11] = (twd_vfn_t)&shim_ctx_vs_set_shader;
    g_ctx_vtbl[12] = (twd_vfn_t)&shim_ctx_draw_indexed;
    g_ctx_vtbl[13] = (twd_vfn_t)&shim_ctx_draw;
    g_ctx_vtbl[14] = (twd_vfn_t)&shim_ctx_map;
    g_ctx_vtbl[15] = (twd_vfn_t)&shim_ctx_unmap;
    g_ctx_vtbl[16] = (twd_vfn_t)&shim_ctx_ps_set_constant_buffers;
    g_ctx_vtbl[17] = (twd_vfn_t)&shim_ctx_ia_set_input_layout;
    g_ctx_vtbl[18] = (twd_vfn_t)&shim_ctx_ia_set_vertex_buffers;
    g_ctx_vtbl[19] = (twd_vfn_t)&shim_ctx_ia_set_index_buffer;
    g_ctx_vtbl[24] = (twd_vfn_t)&shim_ctx_ia_set_primitive_topology;
    g_ctx_vtbl[33] = (twd_vfn_t)&shim_ctx_om_set_render_targets;
    g_ctx_vtbl[44] = (twd_vfn_t)&shim_ctx_rs_set_viewports;
    g_ctx_vtbl[45] = (twd_vfn_t)&shim_ctx_rs_set_scissor_rects;
    g_ctx_vtbl[47] = (twd_vfn_t)&shim_ctx_copy_resource;
    g_ctx_vtbl[48] = (twd_vfn_t)&shim_ctx_update_subresource;
    g_ctx_vtbl[50] = (twd_vfn_t)&shim_ctx_clear_rtv;
    g_ctx_vtbl[53] = (twd_vfn_t)&shim_ctx_clear_dsv;

    for (i = 0; i < sizeof(g_swap_vtbl) / sizeof(g_swap_vtbl[0]); i++) {
        g_swap_vtbl[i] = (twd_vfn_t)&shim_noop_ok;
    }
    g_swap_vtbl[0]  = (twd_vfn_t)&shim_query_interface;
    g_swap_vtbl[1]  = (twd_vfn_t)&shim_add_ref;
    g_swap_vtbl[2]  = (twd_vfn_t)&shim_release;
    g_swap_vtbl[8]  = (twd_vfn_t)&shim_swap_present;
    g_swap_vtbl[9]  = (twd_vfn_t)&shim_swap_get_buffer;
    g_swap_vtbl[13] = (twd_vfn_t)&shim_swap_resize_buffers;

    for (i = 0; i < sizeof(g_dxgi_dev_vtbl) / sizeof(g_dxgi_dev_vtbl[0]); i++) {
        g_dxgi_dev_vtbl[i] = (twd_vfn_t)&shim_noop_ok;
    }
    g_dxgi_dev_vtbl[0] = (twd_vfn_t)&shim_query_interface;
    g_dxgi_dev_vtbl[1] = (twd_vfn_t)&shim_add_ref;
    g_dxgi_dev_vtbl[2] = (twd_vfn_t)&shim_release;
    g_dxgi_dev_vtbl[7] = (twd_vfn_t)&shim_dxgi_get_adapter;

    for (i = 0; i < sizeof(g_dxgi_adapter_vtbl) / sizeof(g_dxgi_adapter_vtbl[0]); i++) {
        g_dxgi_adapter_vtbl[i] = (twd_vfn_t)&shim_noop_ok;
    }
    g_dxgi_adapter_vtbl[0]  = (twd_vfn_t)&shim_query_interface;
    g_dxgi_adapter_vtbl[1]  = (twd_vfn_t)&shim_add_ref;
    g_dxgi_adapter_vtbl[2]  = (twd_vfn_t)&shim_release;
    g_dxgi_adapter_vtbl[8]  = (twd_vfn_t)&shim_dxgi_adapter_get_desc1;
    g_dxgi_adapter_vtbl[10] = (twd_vfn_t)&shim_dxgi_adapter_get_desc1;

    g_vtbls_init = 1;
}

int32_t twd_d3d11_create_device_shim(
    twd_window_t *window,
    uint32_t width,
    uint32_t height,
    uint32_t *out_feature_level,
    void **out_device,
    void **out_context,
    void **out_swapchain) {
    init_shim_vtbls();
    int w = width ? (int)width : 1280;
    int h = height ? (int)height : 720;
    if (twd_window_is_valid(window)) {
        twd_window_get_client_rect(window, &w, &h);
        if (w <= 0) w = 1280;
        if (h <= 0) h = 720;
    }
    twd_gfx_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    desc.native_window = twd_window_native_handle(window)
        ? twd_window_native_handle(window) : (void *)window;
#ifdef __ANDROID__
    if (twd_android_get_native_window() != NULL) {
        desc.native_window = twd_android_get_native_window();
    }
#endif
    desc.width = (uint32_t)w;
    desc.height = (uint32_t)h;
    desc.preferred_backend = -1;
    desc.vsync = 1;

    twd_gfx_device_t *gfx = twd_gfx_device_create(&desc);
    if (!gfx) return (int32_t)0x8007000Eu;

    shim_com_obj_t *ctx = alloc_shim_obj(g_ctx_vtbl, TWD_KIND_CONTEXT, gfx, NULL);
    shim_com_obj_t *dev = alloc_shim_obj(g_dev_vtbl, TWD_KIND_DEVICE, gfx, ctx);
    shim_com_obj_t *sw  = out_swapchain
                        ? alloc_shim_obj(g_swap_vtbl, TWD_KIND_SWAP, gfx, NULL)
                        : NULL;
    twd_gfx_device_destroy(gfx); /* transfer ownership to COM wrappers */
    if (!ctx || !dev || (out_swapchain && !sw)) {
        if (dev) shim_release(dev);
        else if (ctx) shim_release(ctx);
        if (sw) shim_release(sw);
        return (int32_t)0x8007000Eu;
    }
    if (out_feature_level) *out_feature_level = TWD_D3D11_FEATURE_LEVEL_11_0;
    if (out_context) {
        shim_add_ref(ctx);
        *out_context = ctx;
    }
    if (out_device) *out_device = dev;
    else shim_release(dev);
    if (out_swapchain) *out_swapchain = sw;
    return 0;
}

twd_gfx_device_t *twd_d3d11_get_gfx_device(void *d3d11_device) {
    shim_com_obj_t *o = (shim_com_obj_t *)d3d11_device;
    if (!o || o->magic != TWD_OBJ_MAGIC) return NULL;
    return o->gfx;
}
