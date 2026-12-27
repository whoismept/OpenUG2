/* Fullscreen EA movie host. Uses the existing renderer and mono 44.1 kHz audio device. */
#include "movie_screen.h"
#include "audio.h"
#include "movie_pcm.h"
#include "movie_player.h"
#include "rhi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MS_MAX_SIDE 1024
#define MS_AUDIO_TAIL 0.25

static MsEventHandler ms_events;
static void *ms_events_user;
void ms_set_event_handler(MsEventHandler handler, void *user) {
    ms_events = handler;
    ms_events_user = user;
}

struct MovieScreen {
    MoviePlayer *mp;
    char name[128];
    int w, h;
    unsigned char *rgb;
    long rgb_frame;

    SDL_AudioDeviceID adev;
    SDL_AudioDeviceID adev_want;
    MoviePcm *pcm;
    AudioSink sink;
    int silent;
    int sound;

    RhiTexture tex;
    RhiSampler sampler;
    RhiShader shader;
    RhiBuffer vbo;
    RhiVertexLayout layout;
    RhiPipeline pipe;
    int view_w, view_h;
    RhiStateSnapshot saved;
    int prepared;

    Uint64 t0;
    Uint64 freq;
    double clock;
    long frames_shown;
    int finished;
};

static char ms_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c; }

static int ms_equal(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        char x = ms_lower(*a), y = ms_lower(*b);
        if (x == '\\') x = '/';
        if (y == '\\') y = '/';
        if (x != y) return 0;
    }
    return !*a && !*b;
}

static int ms_has_vp6(const char *s) {
    size_t n = strlen(s);
    return n > 4 && ms_equal(s + n - 4, ".vp6");
}

static int ms_name_ok(const char *name) {
    const char *p;
    if (!name || !*name || strlen(name) >= 96) return 0;
    for (p = name; *p; p++)
        if ((unsigned char)*p < 32 || *p == ':' || *p == '*' || *p == '?') return 0;
    if (strstr(name, "..")) return 0;
    p = strrchr(name, '/');
    p = p ? p + 1 : name;
    if (!*p || *p == '.') return 0;
    if (p == name) {
        const char *dot = strrchr(p, '.');
        if (dot && !ms_has_vp6(p)) return 0;
    }
    return 1;
}

static void ms_stem(char *out, size_t n, const char *name) {
    const char *p = strrchr(name, '/');
    size_t len;
    p = p ? p + 1 : name;
    len = strlen(p);
    if (ms_has_vp6(p)) len -= 4;
    if (len >= n) len = n - 1;
    memcpy(out, p, len);
    out[len] = 0;
}

static MoviePlayer *ms_open_try(const char *root, const char *name) {
    char path[1200];
    int n;
    if (strchr(name, '/'))
        n = snprintf(path, sizeof path, "%s/%s", root, name);
    else if (ms_has_vp6(name))
        n = snprintf(path, sizeof path, "%s/MOVIES/%s", root, name);
    else {
        n = snprintf(path, sizeof path, "%s/MOVIES/%s.vp6", root, name);
        if (n < (int)sizeof path) {
            MoviePlayer *mp = mp_open(path);
            if (mp) return mp;
        }
        n = snprintf(path, sizeof path, "%s/%s.vp6", root, name);
    }
    if (n >= (int)sizeof path) return NULL;
    return mp_open(path);
}

static void ms_to_rgb(MovieScreen *ms) {
    const uint8_t *py = mp_frame(ms->mp, 0), *pu = mp_frame(ms->mp, 1), *pv = mp_frame(ms->mp, 2);
    int ys = mp_y_stride(ms->mp), cs = mp_c_stride(ms->mp);
    int y, x;
    if (!py || !pu || !pv) return;
    for (y = 0; y < ms->h; y++) {
        const uint8_t *ry = py + (size_t)(ms->h - 1 - y) * ys;
        const uint8_t *ru = pu + (size_t)((ms->h - 1 - y) >> 1) * cs;
        const uint8_t *rv = pv + (size_t)((ms->h - 1 - y) >> 1) * cs;
        unsigned char *row = ms->rgb + (size_t)y * ms->w * 4;
        for (x = 0; x < ms->w; x++) {
            int c = (int)ry[x] - 16, d = (int)ru[x >> 1] - 128, e = (int)rv[x >> 1] - 128;
            int r = (298 * c + 409 * e + 128) >> 8;
            int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
            int b = (298 * c + 516 * d + 128) >> 8;
            row[x * 4 + 0] = (unsigned char)(r < 0 ? 0 : (r > 255 ? 255 : r));
            row[x * 4 + 1] = (unsigned char)(g < 0 ? 0 : (g > 255 ? 255 : g));
            row[x * 4 + 2] = (unsigned char)(b < 0 ? 0 : (b > 255 ? 255 : b));
            row[x * 4 + 3] = 255;
        }
    }
}

#ifdef N2_GLES
#define MS_SHADER_HEADER "precision mediump float;\n"
#else
#define MS_SHADER_HEADER "#version 120\n"
#endif
static const char ms_vs_body[] = MS_SHADER_HEADER
    "attribute vec2 aPos;\n"
    "attribute vec2 aUV;\n"
    "varying vec2 vUV;\n"
    "void main(void) {\n"
    "    gl_Position = vec4(aPos, 0.0, 1.0);\n"
    "    vUV = aUV;\n"
    "}\n";

static const char ms_fs_body[] = MS_SHADER_HEADER
    "varying vec2 vUV;\n"
    "uniform sampler2D uTex;\n"
    "void main(void) {\n"
    "    gl_FragColor = texture2D(uTex, vUV);\n"
    "}\n";

static int ms_gpu_prepare(MovieScreen *ms) {
    static const char *const attribs[] = {"aPos", "aUV"};
    RhiTextureDesc td;
    RhiBufferDesc bd;
    RhiPipelineDesc pd;

    ms->shader = rhi_shader_create(&(RhiShaderDesc){
        ms_vs_body, ms_fs_body, attribs, 2, "movie", NULL, 0});
    if (!ms->shader.id) return 0;
    ms->sampler = rhi_sampler_create(&(RhiSamplerDesc){RHI_FILTER_LINEAR, RHI_FILTER_LINEAR,
                                                      RHI_MIP_NONE, RHI_WRAP_CLAMP,
                                                      RHI_WRAP_CLAMP, 1.0f});
    if (!ms->sampler.id) return 0;
    memset(&td, 0, sizeof td);
    td.type = RHI_TEXTURE_2D;
    td.format = RHI_FORMAT_RGBA8;
    td.width = ms->w;
    td.height = ms->h;
    td.usage = RHI_TEXTURE_SAMPLED;
    ms->tex = rhi_texture_create(&td);
    if (!ms->tex.id) return 0;
    rhi_texture_set_sampler(ms->tex, ms->sampler);
    if (rhi_texture_upload(ms->tex, 0, 0, ms->rgb, (size_t)ms->w * ms->h * 4) != RHI_OK)
        return 0;
    memset(&bd, 0, sizeof bd);

    bd.usage = RHI_BUFFER_VERTEX;
    bd.update = RHI_UPDATE_STREAM;
    ms->vbo = rhi_buffer_create(&bd);
    if (!ms->vbo.id) return 0;
    ms->layout.attrib_count = 2;
    ms->layout.attribs[0].location = 0;
    ms->layout.attribs[0].stream = 0;
    ms->layout.attribs[0].offset = 0;
    ms->layout.attribs[0].format = RHI_VERTEX_FLOAT2;
    ms->layout.attribs[1].location = 1;
    ms->layout.attribs[1].stream = 0;
    ms->layout.attribs[1].offset = 2 * (uint32_t)sizeof(float);
    ms->layout.attribs[1].format = RHI_VERTEX_FLOAT2;
    ms->layout.stride[0] = 4 * (uint32_t)sizeof(float);
    rhi_pipeline_desc_init(&pd);
    pd.shader = ms->shader;
    pd.vertex = ms->layout;
    pd.primitive = RHI_PRIMITIVE_TRIANGLES;
    pd.cull = RHI_CULL_NONE;
    pd.depth_test = 0;
    pd.depth_write = 0;
    ms->pipe = rhi_pipeline_create(&pd);
    if (!ms->pipe.id) return 0;
    ms->prepared = 1;
    return 1;
}

static void ms_gpu_release(MovieScreen *ms) {
    rhi_buffer_destroy(ms->vbo);
    rhi_texture_destroy(ms->tex);
    rhi_shader_destroy(ms->shader);
    ms->vbo = (RhiBuffer){0};
    ms->tex = (RhiTexture){0};
    ms->shader = (RhiShader){0};
    ms->pipe = (RhiPipeline){0};
    ms->view_w = ms->view_h = 0;
    ms->prepared = 0;
}

static void ms_rect(int win_w, int win_h, int pic_w, int pic_h, float out[4]) {
    double sx = (double)win_w / pic_w, sy = (double)win_h / pic_h;
    double s = sx < sy ? sx : sy, w, h;
    w = pic_w * s;
    h = pic_h * s;
    if (w > win_w) w = win_w;
    if (h > win_h) h = win_h;
    out[0] = (float)(-(w * 0.5) / win_w * 2.0);
    out[1] = (float)(-(h * 0.5) / win_h * 2.0);
    out[2] = (float)((w * 0.5) / win_w * 2.0);
    out[3] = (float)((h * 0.5) / win_h * 2.0);
}

static int ms_gpu_quad(MovieScreen *ms, int win_w, int win_h) {
    float r[4], v[24];

    ms_rect(win_w, win_h, ms->w == ms->h ? ms->h * 4 / 3 : ms->w, ms->h, r);
    v[0] = r[0];  v[1] = r[1];  v[2] = 0.0f; v[3] = 1.0f;
    v[4] = r[2];  v[5] = r[1];  v[6] = 1.0f; v[7] = 1.0f;
    v[8] = r[0];  v[9] = r[3];  v[10] = 0.0f; v[11] = 0.0f;
    v[12] = r[0]; v[13] = r[3]; v[14] = 0.0f; v[15] = 0.0f;
    v[16] = r[2]; v[17] = r[1]; v[18] = 1.0f; v[19] = 1.0f;
    v[20] = r[2]; v[21] = r[3]; v[22] = 1.0f; v[23] = 0.0f;
    if (rhi_buffer_replace(ms->vbo, sizeof v, v) != RHI_OK) return 0;
    ms->view_w = win_w;
    ms->view_h = win_h;
    return 1;
}

void ms_draw(MovieScreen *ms) {
    int32_t w = 0, h = 0;
    if (!ms || ms->finished || !ms->frames_shown) return;
    rhi_drawable_size(&w, &h);
    if (w <= 0 || h <= 0) return;
    if (!ms->prepared && !ms_gpu_prepare(ms)) {
        ms->finished = 1;
        return;
    }
    if ((ms->view_w != w || ms->view_h != h) && !ms_gpu_quad(ms, w, h)) return;
    rhi_cmd_save_state(&ms->saved);

    rhi_cmd_set_viewport(0, 0, w, h);
    rhi_cmd_clear_main((const float[4]){0.0f, 0.0f, 0.0f, 1.0f}, 1.0f);
    rhi_cmd_bind_pipeline(ms->pipe);
    rhi_cmd_bind_vertex_buffer(0, ms->vbo, 0);
    rhi_cmd_bind_texture(0, ms->tex);
    rhi_cmd_draw(6, 0);
    rhi_cmd_restore_state(&ms->saved);
}

static void ms_audio_fill(void *user, int16_t *out, int frames) {
    MovieScreen *ms = (MovieScreen *)user;
    mpcm_fill(ms->pcm, out, frames, MP_SAMPLE_RATE, 44100);
}

static void ms_audio_pump(MovieScreen *ms) {
    static int16_t buf[512 * MP_CHANNELS];
    int got, room;
    if (ms->silent) {
        while (mp_take_audio(ms->mp, buf, 512) > 0) {}
        return;
    }
    if (ms->adev) SDL_LockAudioDevice(ms->adev);
    while ((room = mpcm_room(ms->pcm)) > 0 &&
           (got = mp_take_audio(ms->mp, buf, room < 512 ? room : 512)) > 0)
        mpcm_push(ms->pcm, buf, got);
    ms->pcm->eof = mp_audio_done(ms->mp);
    if (ms->adev) SDL_UnlockAudioDevice(ms->adev);
}

static void ms_audio_stop(MovieScreen *ms) {
    if (ms->adev) {
        audio_attach_sink(ms->adev, NULL);
        ms->adev = 0;
        ms->silent = 1;
    }
}

MovieScreen *ms_open(const char *dataroot, const char *name) {
    const char *root = dataroot && *dataroot ? dataroot : ".";
    MovieScreen *ms;
    if (!ms_name_ok(name)) return NULL;
    ms = (MovieScreen *)calloc(1, sizeof *ms);
    if (!ms) return NULL;
    ms->mp = ms_open_try(root, name);
    if (!ms->mp) { free(ms); return NULL; }
    ms_stem(ms->name, sizeof ms->name, name);
    ms->w = mp_width(ms->mp);
    ms->h = mp_height(ms->mp);
    ms->rgb_frame = -1;
    if (ms->w <= 0 || ms->h <= 0 || ms->w > MS_MAX_SIDE || ms->h > MS_MAX_SIDE ||
        (ms->w & 1) || (ms->h & 1)) {
        mp_close(ms->mp);
        free(ms);
        return NULL;
    }
    ms->rgb = (unsigned char *)malloc((size_t)ms->w * (size_t)ms->h * 4);
    ms->pcm = (MoviePcm *)calloc(1, sizeof *ms->pcm);
    if (!ms->rgb || !ms->pcm) {
        free(ms->rgb);
        free(ms->pcm);
        mp_close(ms->mp);
        free(ms);
        return NULL;
    }
    ms->freq = SDL_GetPerformanceFrequency();
    if (!ms->freq) ms->freq = 1000;
    ms->view_w = ms->view_h = -1;
    ms->silent = 1;
    return ms;
}

static int ms_audio_try(MovieScreen *ms) {
    const SDL_AudioDeviceID adev = ms->adev_want;
    if (!adev || !mp_has_audio(ms->mp)) return 0;
    if (SDL_GetAudioDeviceStatus(adev) != SDL_AUDIO_PLAYING) return 0;

    mp_step(ms->mp, ms->clock);
    ms->silent = 0;
    ms_audio_pump(ms);
    ms->sink.fill = ms_audio_fill;
    ms->sink.user = ms;
    audio_attach_sink(adev, &ms->sink);
    ms->adev = adev;
    ms->sound = 1;

    return 1;
}

int ms_audio(MovieScreen *ms, SDL_AudioDeviceID adev) {
    if (!ms || ms->t0 || !adev) return 0;
    ms->adev_want = adev;
    return ms_audio_try(ms);
}

void ms_close(MovieScreen *ms) {
    if (!ms) return;
    ms_audio_stop(ms);
    ms->adev_want = 0;
    ms_gpu_release(ms);
    free(ms->rgb);
    free(ms->pcm);
    mp_close(ms->mp);
    free(ms);
}

const char *ms_name(const MovieScreen *ms) { return ms ? ms->name : ""; }
long ms_frames_shown(const MovieScreen *ms) { return ms ? ms->frames_shown : 0; }
int ms_finished(const MovieScreen *ms) { return !ms || ms->finished; }

void ms_skip(MovieScreen *ms) {
    if (!ms || ms->finished) return;
    ms->finished = 1;
    ms_audio_stop(ms);
}

int ms_pump_event(MovieScreen *ms, const SDL_Event *e) {
    if (!ms || ms->finished || !e) return 0;
    switch (e->type) {
    case SDL_KEYDOWN:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_JOYBUTTONDOWN:
    case SDL_FINGERDOWN:
        ms_skip(ms);
        return 1;
    default:
        return 0;
    }
}

int ms_step(MovieScreen *ms) {
    double fps, wall;
    long shown;

    if (!ms || ms->finished) return 0;
    if (ms->adev && SDL_GetAudioDeviceStatus(ms->adev) != SDL_AUDIO_PLAYING) {
        ms_audio_stop(ms);
        ms->adev_want = 0;
    }
    fps = mp_fps(ms->mp) > 0.0 ? mp_fps(ms->mp) : 25.0;
    if (!ms->t0) {
        ms->t0 = SDL_GetPerformanceCounter();

        if (mp_step(ms->mp, 0.0) < 0) {
            ms->finished = 1;
            ms_audio_stop(ms);
            return 0;
        }
    }
    ms_audio_pump(ms);

    if (ms->silent && ms->adev_want) ms_audio_try(ms);
    wall = (double)(SDL_GetPerformanceCounter() - ms->t0) / (double)ms->freq;

    ms->clock = wall;

    if (mp_step(ms->mp, ms->clock) < 0) {
        ms->finished = 1;
        ms_audio_stop(ms);
        return 0;
    }
    shown = (long)mp_current_frame(ms->mp) + 1;
    if (shown > ms->frames_shown) {
        ms->frames_shown = shown;
        if (shown - 1 != ms->rgb_frame) {
            ms->rgb_frame = shown - 1;
            ms_to_rgb(ms);
            if (ms->prepared &&
                rhi_texture_upload(ms->tex, 0, 0, ms->rgb,
                                   (size_t)ms->w * (size_t)ms->h * 4) != RHI_OK)
                ms_skip(ms);
        }
    }

    /* Keep the last frame for its complete display interval, including when silent. */
    if (mp_done(ms->mp) &&
        wall >= (double)mp_frame_count(ms->mp) / fps + (ms->sound ? MS_AUDIO_TAIL : 0)) {
        ms->finished = 1;
        ms_audio_stop(ms);
    }
    return !ms->finished;
}

int ms_play(MovieScreen *movie, SDL_AudioDeviceID device) {
    if (!movie) return 1;
    ms_audio(movie, device);
    while (!ms_finished(movie)) {
        SDL_Event event;
        RhiFrameInfo frame;
        RhiResult result;
        while (SDL_PollEvent(&event)) {
            if (ms_events) ms_events(ms_events_user, &event);
            if (event.type == SDL_QUIT ||
                (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE)) {
                ms_close(movie);
                return 0;
            }
            ms_pump_event(movie, &event);
        }
        if (!ms_step(movie)) break;
        result = rhi_frame_begin(&frame);
        if (result == RHI_ERR_SKIP_FRAME) { SDL_Delay(10); continue; }
        if (result != RHI_OK) break;
        ms_draw(movie);
        rhi_frame_end();
        SDL_Delay(1);
    }
    ms_close(movie);
    return 1;
}
