/* Exercise driving samples and fallback through the real mixer and callback. */
#include "../src/audio.c"
#include "mix_levels.h"
#include <errno.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p,0700)
#endif
#include "sfx_test_bank.h"

#ifdef SFX_RENDER_GUARD
static int rendering;
void *__real_malloc(size_t n);
void *__real_calloc(size_t n, size_t size);
void *__real_realloc(void *p, size_t n);
FILE *__real_fopen(const char *p, const char *m);
size_t __real_fread(void *p, size_t s, size_t n, FILE *f);
void *__wrap_malloc(size_t n) { assert(!rendering); return __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t s) { assert(!rendering); return __real_calloc(n,s); }
void *__wrap_realloc(void *p, size_t n) { assert(!rendering); return __real_realloc(p,n); }
FILE *__wrap_fopen(const char *p, const char *m) { assert(!rendering); return __real_fopen(p,m); }
size_t __wrap_fread(void *p, size_t s, size_t n, FILE *f) {
    assert(!rendering); return __real_fread(p,s,n,f);
}
#define GUARD(x) do { rendering=1; x; rendering=0; } while (0)
#else
#define GUARD(x) do { x; } while (0)
#endif
static void callback(int16_t *out, int n) { GUARD(audio_cb(NULL,(Uint8 *)out,n * (int)sizeof *out)); }

static void bank(const char *root, const char *folder, const char *name) {
    char path[600]; fixture_bank(root, path, sizeof path, folder, name);
}
static void path_for(char *path, size_t cap, const char *root, const char *folder, const char *name) {
    snprintf(path, cap, "%s/SOUND/%s/%s", root, folder, name);
}
static void varied_road(const char *root) {
    char path[600]; path_for(path, sizeof path, root, "IG_GLOBAL", "ROADNOISE_00_MB.abk");
    FILE *f = fopen(path, "r+b"); assert(f);
    for (int frame = 0; frame < 10; frame++) for (int n = 0; n < 28; n++) {
        unsigned value = 8192 + 24 * (frame * 28 + n);
        assert(fseek(f, 64 + 1024 + 4 * 610 + frame * 61 + 5 + 2 * n, SEEK_SET) == 0);
        assert(fputc(value >> 8, f) != EOF); assert(fputc(value & 255, f) != EOF);
    }
    assert(fclose(f) == 0);
}
static void distinct_downshift(const char *root) {
    char path[600]; path_for(path, sizeof path, root, "SHIFTING", "GEAR_MED_Base.abk");
    FILE *f=fopen(path,"r+b"); assert(f);
    for (int frame=0;frame<10;frame++) for (int n=0;n<28;n++) {
        assert(fseek(f,64+1024+610+frame*61+5+2*n,SEEK_SET)==0);
        assert(fputc(0x30,f)!=EOF); assert(fputc(0,f)!=EOF);
    }
    assert(fclose(f)==0);
}
static int any(const int16_t *p, int n) {
    for (int i = 0; i < n; i++) if (p[i]) return 1;
    return 0;
}
static void render(SfxGame *g, SfgInput in, int16_t *out, int n) {
    memset(out, 0, (size_t)n * sizeof *out);
    GUARD(sfg_render(g, &in, out, n));
}
static void sample_tests(const char *root) {
    int16_t out[512], slow[512], fast[512];
    SfgInput in = {.master=1, .sfx_volume=1, .tire_volume=1, .skid_gain=1, .road_gain=1, .gear=1};
    SfxGame *g = sfg_create(root, 8000); assert(g);
    assert((sfg_groups(g) & 15) == 15);
    render(g, in, out, 512); assert(!any(out,512));
    in.skid = .35f; render(g, in, out, 512);
    assert(out[511] > 5700 && out[511] < 5900);
    in.skid = 0; render(g, in, out, 512);
    assert(out[0] && !out[511]);
    render(g, in, out, 512); assert(!any(out,512));
    in.gear = 2; render(g, in, out, 512);
    int up = out[0]; assert(up > 1200 && up < 1300 && !out[511]);
    render(g, in, out, 512); assert(!any(out,512));
    in.gear = 1; render(g, in, out, 512); assert(out[0] > up * 1.4f && !out[511]);
    render(g, in, out, 512); assert(!any(out,512));
    in.gear = 0; render(g, in, out, 512); assert(!any(out,512));
    in.gear = 1; render(g, in, out, 512); assert(!any(out,512));
    in.road = .175f; in.speed = 0; render(g, in, out, 512); int half = out[511];
    in.road = .35f; render(g, in, out, 512); assert(out[511] > half * 1.4f);
    sfg_destroy(g);
    g = sfg_create(root, 8000); in.speed = 0; render(g, in, slow, 512); sfg_destroy(g);
    g = sfg_create(root, 8000); in.speed = 78; render(g, in, fast, 512); sfg_destroy(g);
    assert(abs(slow[200]-(int)((8192+24*150)*.707f)) <= 2);
    assert(abs(fast[200]-(int)((8192+24*250)*.707f)) <= 2);
    assert(road_noise_level(0) == 0 && road_noise_level(44.7f) > road_noise_level(20));
    assert(road_noise_level(80) < road_noise_level(44.7f));
    g = sfg_create(root, 8000); in.gear = 2; in.skid = .35f; in.road = .35f;
    for (int i=0;i<512;i++) out[i]=32760;
    GUARD(sfg_render(g, &in, out, 512));
    assert(out[511] == 32767); sfg_destroy(g);
}
static void category_volume_tests(const char *root) {
    int16_t out[128];
    SfgInput in = {.master=1, .sfx_volume=1, .tire_volume=0, .skid_gain=1, .road_gain=1, .gear=1};
    SfxGame *g = sfg_create(root, 8000); assert(g);
    in.hit=.45f; render(g,in,out,64); assert(out[0] == 3277);
    in.hit=0; in.sfx_volume=.5f; render(g,in,out,64); assert(out[0] == 1638);
    in.sfx_volume=0; in.skid=.35f; in.tire_volume=1;
    render(g,in,out,128); assert(out[127] > 5700);
    in.tire_volume=.5f; render(g,in,out,128); assert(out[127] > 2800 && out[127] < 3000);
    in.tire_volume=0; in.sfx_volume=1; in.skid=0; in.gear=2;
    render(g,in,out,64); assert(out[0] > 1200 && out[0] < 1300);
    in.sfx_volume=.5f; render(g,in,out,64); assert(out[0] > 600 && out[0] < 650);
    in.master=0; render(g,in,out,64); assert(!any(out,64));
    sfg_destroy(g);
}
static void partial_tests(const char *root) {
    char path[600];
    path_for(path, sizeof path, root, "SKIDS", "SKID_PAV_MB.abk");
    assert(remove(path) == 0);
    SfxGame *g = sfg_create(root, 8000); assert(g);
    assert(sfg_groups(g) == (SFG_HAS_IMPACT | SFG_HAS_ROAD | SFG_HAS_SHIFT));
    sfg_destroy(g);
    FILE *f = fopen(path, "wb"); assert(f); assert(fwrite("bad",1,3,f)==3); assert(fclose(f)==0);
    g = sfg_create(root, 8000); assert(g && !(sfg_groups(g) & SFG_HAS_SKID));
    SfgInput in = {.master=1, .sfx_volume=1, .tire_volume=1,.road=.35f,.road_gain=1,.gear=1}; int16_t out[512];
    render(g,in,out,512); assert(any(out,512)); in.gear=2; in.road=0;
    render(g,in,out,512); assert(any(out,512)); sfg_destroy(g);
    bank(root, "SKIDS", "SKID_PAV_MB.abk");
    path_for(path, sizeof path, root, "IG_GLOBAL", "MB_Stich_Collision.abk");
    assert(remove(path)==0); g=sfg_create(root,8000); assert(g);
    assert(sfg_groups(g)==(SFG_HAS_SKID|SFG_HAS_ROAD|SFG_HAS_SHIFT));
    in.skid=.35f; in.skid_gain=1; in.road=.35f; render(g,in,out,512); assert(any(out,512));
    sfg_destroy(g); collision_fixture(root,path,sizeof path);
}
static void callback_tests(const char *root) {
    char path[600], menu_path[600]; int16_t out[2048];
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    SDL_AudioDeviceID dev = audio_init(); assert(dev); SDL_PauseAudioDevice(dev, 1);
    fixture(root, menu_path, sizeof menu_path); audio_menu_start(dev, root); audio_race_start(dev, root);
    assert(race_sounds && (sfg_groups(race_sounds) & SFG_HAS_SKID));
    g_engine.master_volume = g_hit = g_scrape = g_road_vol = 0; g_skid = .35f;
    callback(out,2048);
    /* Constant fixture reaches a constant level; synth noise would perturb it. */
    for (int i=500;i<1900;i++) assert(out[i] == out[500]);
    audio_pause(dev, 1); callback(out,2048); assert(!any(out,2048));
    audio_pause(dev, 0); callback(out,2048); assert(any(out,2048));
    audio_race_stop();
    /* Compare the callback with an independent sample-only mixer, including
       after a pause. A synthesized road stand-in would make the buffers differ. */
    g_skid=0; g_road_vol=.35f; g_road_mps=50; g_sfx_gear=1;
    audio_race_start(dev,root); SfxGame *reference=sfg_create(root,44100); assert(reference);
    SfgInput in={.master=1, .sfx_volume=1, .tire_volume=1,.road=.35f,.speed=50,.road_gain=.4f,.skid_gain=.6f,.gear=1};
    int16_t expected[2048]; render(reference,in,expected,2048);
    callback(out,2048); assert(!memcmp(out,expected,sizeof out));
    audio_pause(dev,1); callback(out,2048); assert(!any(out,2048));
    audio_pause(dev,0); render(reference,in,expected,2048);
    callback(out,2048); assert(!memcmp(out,expected,sizeof out));
    sfg_destroy(reference); audio_race_stop(); g_road_vol=0; g_skid=.35f;
    path_for(path,sizeof path,root,"SKIDS","SKID_PAV_MB.abk"); assert(remove(path)==0);
    audio_race_start(dev,root); assert(race_sounds && !(sfg_groups(race_sounds)&SFG_HAS_SKID));
    callback(out,2048); assert(any(out,2048));
    int varying=0; for (int i=501;i<1900;i++) varying |= out[i] != out[500]; assert(varying);
    audio_race_stop(); audio_menu_stop(); SDL_CloseAudioDevice(dev); SDL_Quit();
    assert(remove(menu_path)==0);
}
static void map_fixture(void) {
    unsigned char d[1024] = {0};
    const unsigned a=64, b=512, outputs=64, buses=160, pairs=224;
    le32(d+0x10,a); le32(d+0x14,b); le32(d+a,0); le32(d+b,1);
    le32(d+a+16,outputs); le32(d+b+16,outputs); le32(d+b+12,buses); le32(d+b+20,pairs);
    le32(d+a+outputs,1); le32(d+a+outputs+16,0xc0000001);
    le32(d+b+outputs,3);
    for (unsigned i=0;i<3;i++) {
        unsigned off=b+outputs+16+i*16, id=i ? i+5 : 0;
        le32(d+off,0xc0010000|id); le32(d+off+12,0x30010001);
    }
    le32(d+b+buses,1); le32(d+b+buses+16,0xd0000001);
    le32(d+b+pairs,0xe0010602); le32(d+b+pairs+12,0xe0010702);
    MixLevels levels=MIX_LEVELS_BUILTIN; assert(mix_levels_parse(d,sizeof d,&levels));
    assert(levels.loaded && fabsf(levels.skid-sqrtf(2)) < .001f);
    MixLevels old=levels; le32(d+b+buses+16,0xd0000002);
    assert(!mix_levels_parse(d,sizeof d,&levels)); assert(!memcmp(&old,&levels,sizeof old));
    le32(d+b,2); assert(!mix_pair_gain(d,sizeof d,1,6,&levels.skid));
    assert(!mix_output_db(d,sizeof d,255,1,&levels.skid));
}
static void installed(void) {
    const char *root=getenv("OPENUG2_DATA");
    if (!root || !*root) { puts("installed driving banks: SKIP (OPENUG2_DATA unset)"); return; }
    SfxGame *g=sfg_create(root,44100); assert(g);
    assert((sfg_groups(g) & (SFG_HAS_SKID|SFG_HAS_ROAD|SFG_HAS_SHIFT)) ==
           (SFG_HAS_SKID|SFG_HAS_ROAD|SFG_HAS_SHIFT));
    int16_t out[4096]; SfgInput in={.master=1, .sfx_volume=1, .tire_volume=1,.skid=.35f,.road=.2f,.speed=35,.skid_gain=.6f,.road_gain=.4f,.gear=1};
    render(g,in,out,4096); assert(any(out,4096)); in.gear=2; render(g,in,out,4096); assert(any(out,4096));
    sfg_destroy(g);
    char path[1024]; snprintf(path,sizeof path,"%s/SOUND/MIXMAPS/MAPOUTPUT.mxb",root);
    FILE *f=fopen(path,"rb"); assert(f); unsigned char data[65536]; size_t n=fread(data,1,sizeof data,f); fclose(f);
    MixLevels levels=MIX_LEVELS_BUILTIN; assert(mix_levels_parse(data,n,&levels));
    assert(levels.skid>0 && levels.road>0); printf("installed driving banks and mix map: PASS (skid %.3f, road %.3f)\n",levels.skid,levels.road);
    MixLevels keep=levels; assert(!mix_levels_parse(data,30,&levels));
    assert(!memcmp(&keep,&levels,sizeof keep));
}
static float settle(const TyreSlip w[4], TyreBody b) { TyreNoise n = {0}; for (int k = 0; k < 120; k++) tyre_noise_step(&n, w, &b); return n.level; }
static void all(TyreSlip w[4], TyreSlip v) { for (int k = 0; k < 4; k++) w[k] = v; }
static void tyres(void) {
    const TyreBody line = {20, 0, 0, 0, 1}, bend = {20, .03f, 1, 0, 1}, stop = {20, 0, 0, 1, 1}, slide = {20, .6f, 1, 0, 1};
    TyreSlip w[4];
    all(w, (TyreSlip){1, 1, .01f, .8f, .4f}); assert(settle(w, bend) == 0);          /* an ordinary bend */
    all(w, (TyreSlip){1, 1, 0, 7, .4f}); assert(settle(w, bend) == 0);              /* side speed with grip to spare */
    all(w, (TyreSlip){1, 1, 0, 3, .9f}); float hard = settle(w, bend); assert(hard > .1f && hard < .4f);
    assert(settle(w, line) == 0);                                                   /* full power, no wheelspin */
    TyreNoise n = {0}; for (int k = 0; k < 6; k++) tyre_noise_step(&n, w, &bend); assert(n.level == 0);   /* a short peak */
    all(w, (TyreSlip){1, 1, 0, .1f, .2f}); w[2] = w[3] = (TyreSlip){1, 0, 6, 0, 1}; float spin = settle(w, line);
    assert(spin > .5f && spin < .8f);                                               /* wheelspin off the line */
    all(w, (TyreSlip){1, 0, -20, 0, 1}); float lock = settle(w, stop); assert(lock > .5f && lock < .8f);
    all(w, (TyreSlip){1, 0, -4, 6, 1}); float drift = settle(w, slide); assert(drift > .95f && drift > lock && lock > hard);
    all(w, (TyreSlip){0, 0, -4, 6, 0}); assert(settle(w, slide) == 0);               /* airborne */
    n.level = 1; assert(tyre_noise_step(&n, w, &slide) > .6f);                       /* and it fades, it does not click off */
    all(w, (TyreSlip){1, 0, NAN, 0, NAN}); assert(isfinite(settle(w, slide)));
}
int main(int argc, char **argv) {
    assert(argc==2); char root[512]; snprintf(root,sizeof root,"%s/driving-sfx-fixture",argv[1]);
    char unused[600]; collision_fixture(root,unused,sizeof unused);
    bank(root,"SKIDS","SKID_PAV_MB.abk"); bank(root,"IG_GLOBAL","ROADNOISE_00_MB.abk");
    bank(root,"SHIFTING","GEAR_MED_Base.abk"); varied_road(root); distinct_downshift(root);
    sample_tests(root); category_volume_tests(root); partial_tests(root); callback_tests(root); map_fixture(); tyres(); installed();
    puts("sfx_driving_test: PASS"); return 0;
}
