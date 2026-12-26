/* Exercise the movie host against a recording renderer and SDL dummy audio. */
#include "boot_sequence.h"
#include "career_movie.h"
#include "movie_screen.h"
#include "audio.h"
#include "rhi.h"
#include "synth_movie.h"
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
static unsigned uploads, draws, created, released, nonzero;
static int texture_ready;
static int fail_gpu, quit_on_draw;
static SDL_AudioDeviceID test_device;
typedef struct MovieEvents { int released, skipped; } MovieEvents;
static void input_events(void *user, const SDL_Event *event) {
    MovieEvents *events = user;
    if (event->type == SDL_JOYHATMOTION) events->released++;
    else if (event->type == SDL_KEYDOWN) events->skipped++;
}
static void record_audio(void *unused, Uint8 *stream, int len) {
    (void)unused;
    int16_t *out = (int16_t *)stream;
    /* This callback is installed through the test sink in the second check. */
    memset(out, 0, (size_t)len);
}
RhiShader rhi_shader_create(const RhiShaderDesc *d) {
    assert(d->vertex_source && d->fragment_source && d->attribute_count == 2);
    created++; return (RhiShader){1};
}
RhiTexture rhi_texture_create(const RhiTextureDesc *d) { assert(d->width == 16 && d->height == 16); texture_ready = 0; created++; return (RhiTexture){1}; }
RhiSampler rhi_sampler_create(const RhiSamplerDesc *d) { (void)d; return (RhiSampler){1}; }
RhiResult rhi_texture_set_sampler(RhiTexture t, RhiSampler s) { (void)t; (void)s; return RHI_OK; }
RhiResult rhi_texture_upload(RhiTexture t, int32_t f, int32_t l, const void *p, size_t n) {
    (void)t; (void)f; (void)l; assert(p && n == 16*16*4); texture_ready = 1; uploads++; return RHI_OK;
}
RhiBuffer rhi_buffer_create(const RhiBufferDesc *d) { (void)d; if (fail_gpu) return (RhiBuffer){0}; created++; return (RhiBuffer){1}; }
void rhi_buffer_destroy(RhiBuffer b) { released += !!b.id; }
void rhi_texture_destroy(RhiTexture t) { released += !!t.id; }
void rhi_shader_destroy(RhiShader s) { released += !!s.id; }
RhiResult rhi_buffer_replace(RhiBuffer b, size_t n, const void *p) { (void)b; assert(n == 24*sizeof(float) && p); return RHI_OK; }
void rhi_pipeline_desc_init(RhiPipelineDesc *d) { memset(d, 0, sizeof *d); }
RhiPipeline rhi_pipeline_create(const RhiPipelineDesc *d) { (void)d; return (RhiPipeline){1}; }
void rhi_drawable_size(int32_t *w, int32_t *h) { *w = 640; *h = 480; }
void rhi_cmd_save_state(RhiStateSnapshot *s) { memset(s, 0, sizeof *s); }
void rhi_cmd_restore_state(const RhiStateSnapshot *s) { (void)s; }
RhiResult rhi_cmd_set_viewport(int32_t x, int32_t y, int32_t w, int32_t h) { (void)x; (void)y; assert(w == 640 && h == 480); return RHI_OK; }
RhiResult rhi_cmd_clear_main(const float c[4], float d) { (void)c; (void)d; return RHI_OK; }
void rhi_cmd_bind_pipeline(RhiPipeline p) { (void)p; }
void rhi_cmd_bind_vertex_buffer(uint32_t s, RhiBuffer b, uint32_t o) { (void)s; (void)b; (void)o; }
void rhi_cmd_bind_texture(uint32_t s, RhiTexture t) { (void)s; (void)t; }
void rhi_cmd_draw(uint32_t n, uint32_t first) {
    assert(n == 6 && first == 0 && texture_ready); draws++;
    if (quit_on_draw) { SDL_Event e = {0}; e.type = SDL_QUIT; assert(SDL_PushEvent(&e) == 1); }
}
RhiResult rhi_frame_begin(RhiFrameInfo *f) { memset(f, 0, sizeof *f); return RHI_OK; }
RhiResult rhi_frame_end(void) { return RHI_OK; }
static void save_movie(const char *path, int good) {
    uint8_t bytes[8192]; size_t n = movie_fixture(bytes, 1);
    FILE *f = fopen(path, "wb"); assert(f); assert(fwrite(bytes, 1, good ? n : 10, f) == (good ? n : 10)); fclose(f);
}
/* Wrap the real audio sink so the SDL thread's output can be observed. */
static AudioSink active_sink;
static void observe(void *user, int16_t *out, int frames) {
    (void)user; active_sink.fill(active_sink.user, out, frames);
    for (int i = 0; i < frames; i++) if (out[i]) nonzero++;
}
/* The host uses this test device with the same format as audio_init. */
void audio_attach_sink(SDL_AudioDeviceID device, const AudioSink *sink) {
    SDL_LockAudioDevice(device);
    active_sink = sink ? *sink : (AudioSink){0};
    SDL_UnlockAudioDevice(device);
}
static void sink_callback(void *user, Uint8 *stream, int len) {
    if (active_sink.fill) observe(user, (int16_t *)stream, len / 2);
    else record_audio(user, stream, len);
}
int main(int argc, char **argv) {
    char root[512], movies[600], path[700];
    assert(argc == 2);
    assert(snprintf(root, sizeof root, "%s/movie-boot-XXXXXX", argv[1]) < (int)sizeof root);
    assert(mkdtemp(root));
    snprintf(movies, sizeof movies, "%s/mOvIeS", root); assert(!mkdir(movies, 0700));
    snprintf(path, sizeof path, "%s/THX_logo.VP6", movies); save_movie(path, 1);
    assert(SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS) == 0);
    SDL_AudioSpec want = {0}; want.freq = 44100; want.channels = 1; want.format = AUDIO_S16SYS;
    want.samples = 256; want.callback = sink_callback;
    test_device = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0); assert(test_device);
    SDL_PauseAudioDevice(test_device, 0);
    /* One present reel between absent ones reaches the title transition. */
    assert(boot_sequence_play(root, test_device) == 1);
    SDL_LockAudioDevice(test_device); assert(nonzero && !active_sink.fill); SDL_UnlockAudioDevice(test_device);
    assert(draws && uploads && created == released);
    /* Broken first movie is ignored; the next movie still plays. */
    snprintf(path, sizeof path, "%s/ealogo_en.vp6", movies); save_movie(path, 0);
    unsigned before = draws; assert(boot_sequence_play(root, 0) == 1 && draws > before);
    assert(created == released);
    const Uint32 presses[] = {SDL_KEYDOWN, SDL_MOUSEBUTTONDOWN, SDL_CONTROLLERBUTTONDOWN, SDL_JOYBUTTONDOWN, SDL_FINGERDOWN};
    for (unsigned i = 0; i < sizeof presses / sizeof *presses; i++) {
        MovieScreen *m = ms_open(root, "THX_logo"); assert(m);
        assert(ms_audio(m, test_device));
        SDL_Event e = {0}; e.type = presses[i];
        assert(ms_pump_event(m, &e)); assert(ms_finished(m)); assert(!ms_step(m)); ms_close(m);
        SDL_LockAudioDevice(test_device); assert(!active_sink.fill); SDL_UnlockAudioDevice(test_device);
    }
    /* Pausing the device during playback detaches it without resuming it. */
    MovieScreen *paused = ms_open(root, "THX_logo"); assert(paused);
    assert(ms_audio(paused, test_device));
    SDL_PauseAudioDevice(test_device, 1);
    assert(ms_step(paused));
    assert(SDL_GetAudioDeviceStatus(test_device) == SDL_AUDIO_PAUSED);
    SDL_LockAudioDevice(test_device); assert(!active_sink.fill); SDL_UnlockAudioDevice(test_device);
    ms_close(paused);
    assert(SDL_GetAudioDeviceStatus(test_device) == SDL_AUDIO_PAUSED);
    SDL_PauseAudioDevice(test_device, 0);
    MovieScreen *m = ms_open(root, "THX_logo"); assert(m); assert(ms_step(m));
    fail_gpu = 1; ms_draw(m); assert(ms_finished(m)); ms_close(m); fail_gpu = 0;
    assert(created == released);
    quit_on_draw = 1; assert(boot_sequence_play(root, test_device) == 0); assert(created == released);
    quit_on_draw = 0;
    static Career career;
    career_new(&career);
    unsigned career_before = draws;
    assert(career_movie_play(&career, root, "THX_logo", test_device, NULL));
    assert(draws > career_before && created == released);
    career_before = draws;
    assert(career_movie_play(&career, root, "THX_LOGO", test_device, NULL));
    assert(draws == career_before);
    assert(career_movie_play(&career, root, "Absent", 0, NULL));
    assert(career_owns(&career, "MOVIE/ABSENT"));
    MovieEvents events = {0};
    ms_set_event_handler(input_events, &events);
    SDL_Event event = {0}; event.type = SDL_JOYHATMOTION;
    assert(SDL_PushEvent(&event) == 1);
    event.type = SDL_KEYDOWN; event.key.keysym.sym = SDLK_ESCAPE;
    assert(SDL_PushEvent(&event) == 1);
    assert(ms_play(ms_open(root, "THX_logo"), 0));
    assert(events.released == 1 && events.skipped == 1);
    ms_set_event_handler(NULL, NULL);
    SDL_LockAudioDevice(test_device); assert(!active_sink.fill); SDL_UnlockAudioDevice(test_device);
    SDL_CloseAudioDevice(test_device); SDL_Quit();
    assert(!unlink(path)); snprintf(path, sizeof path, "%s/THX_logo.VP6", movies); assert(!unlink(path));
    assert(!rmdir(movies) && !rmdir(root));
    puts("boot movies: sound, silent fallback, missing/corrupt files, skip inputs, GPU failure quit and career one-shot playback passed");
    return 0;
}
