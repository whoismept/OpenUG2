/* Exercise the real callback and device lifetime without opening a game. */
#include "../src/audio.c"
#include <assert.h>

/* No music source is attached in this audio-only fixture. */
void music_player_render(MusicPlayer *p,int16_t *out,int frames)
{
    (void)p;(void)out;(void)frames;assert(0);
}

static long long energy(const int16_t *out,int n)
{
    long long value=0;
    for (int i=0;i<n;i++) value+=(long long)out[i]*out[i];
    return value;
}
static void render(int16_t *out)
{
    memset(out,0,1024*sizeof *out);
    audio_cb(NULL,(Uint8 *)out,1024*sizeof *out);
}
/* Compile the actual host fragment with only its surrounding scene queries
 * stubbed. In particular a finisher can wait with the driving state still 1. */
static int rh_is_open(void *view) { return view!=NULL; }
static int pr_is_open(void *view) { return view!=NULL; }
static void finish_frame(SDL_AudioDeviceID adev)
{
    int nitro_active=1,pause_frame=0,race_state=1,driving_keys=1;
    int pose_snap=0,intro_view=0,pending_car=-1,pending_track=-1;
    void *replay=NULL,*postrace=NULL;
    struct { struct { struct { int active,finished; } race; } city; } world={{{1,1}}};
#include "car_sounds_frame.h"
}
int main(void)
{
    assert(SDL_Init(SDL_INIT_AUDIO)==0);
    int16_t out[1024];
    for (int pass=0;pass<2;pass++) {
        SDL_AudioDeviceID device=audio_init();assert(device);
        SDL_PauseAudioDevice(device,1);
        audio_race_start(device,"build/scratch/no-such-car-sounds");
        assert(car_audio && car_audio_device==device);
        g_vol_engine=0;g_engine.master_volume=1;g_road_vol=g_skid=g_hit=g_scrape=0;
        g_vol_master=g_vol_sfx=1;
        CarNitrous *v=&car_audio->nos[0];v->loaded=1;
        car_audio->nos_bus=1;v->envelope_ms=450;v->delay_ms=300;
        v->pitch_ms=6000;v->pitch_base=1;
        for (int i=0;i<4;i++) {
            v->clip[i]=(SfxClip){malloc(512*sizeof(int16_t)),512,44100};assert(v->clip[i].pcm);
            for (int j=0;j<512;j++) v->clip[i].pcm[j]=6000;
            v->sample_gain[i]=1;
        }
        v->gain[0]=v->gain[1]=v->gain[2]=1;
        audio_car_sounds_input(device+1,1,0);render(out);assert(!energy(out,1024));
        audio_car_sounds_input(device,1,0);render(out);assert(energy(out,1024)>0);
        /* The nitrous follows the level the engine is played at: half gives a quarter of the energy. */
        audio_car_sounds_input(device,0,1);audio_car_sounds_input(device,1,0);render(out);
        long long full=energy(out,1024);
        g_engine.master_volume=.5f;audio_car_sounds_input(device,0,1);audio_car_sounds_input(device,1,0);render(out);
        long long half=energy(out,1024);assert(full>0 && half>full/5 && half<full/3);
        g_engine.master_volume=1;
        /* Pause discards one-shots and loops before an engine callback can return. */
        audio_pause(device,1);assert(!car_audio_active && !car_audio->nos_on);
        render(out);assert(!energy(out,1024));
        audio_pause(device,0);SDL_PauseAudioDevice(device,1);
        audio_car_sounds_input(device,1,0);render(out);assert(energy(out,1024)>0);
        finish_frame(device);render(out);assert(!energy(out,1024));
        audio_car_sounds_input(device,1,0);render(out);assert(energy(out,1024)>0);
        audio_car_sounds_input(device,0,1);render(out);assert(!energy(out,1024));
        audio_car_sounds_input(device,1,0);render(out);assert(energy(out,1024)>0);
        g_vol_sfx=0;render(out);assert(!energy(out,1024) && !car_audio->nos_on);
        g_vol_sfx=1;audio_car_sounds_input(device,0,0);render(out);assert(!energy(out,1024));
        audio_car_sounds_input(device,1,0);render(out);assert(energy(out,1024)>0);
        audio_attach_sink(device,NULL);render(out);assert(!energy(out,1024));
        audio_race_stop();assert(!car_audio && !car_audio_device);
        render(out);assert(!energy(out,1024));
        SDL_CloseAudioDevice(device);
    }
    SDL_Quit();puts("car_sounds_host_test: PASS");return 0;
}
