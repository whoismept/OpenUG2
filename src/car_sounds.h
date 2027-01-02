/* Data-driven nitrous voices. All operations are serialized by the host. */
#ifndef OPENUG2_CAR_SOUNDS_H
#define OPENUG2_CAR_SOUNDS_H
#include "sfx_play.h"
#include "data_path.h"
#include "mix_levels.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
    SfxBank bank;
    SfxClip clip[4];
    float sample_gain[4];
    float gain[3], pitch_base, pitch_target, pitch_offset;
    unsigned envelope_ms, pitch_ms, delay_ms;
    int loaded;
} CarNitrous;

typedef struct CarSounds {
    SfxPlayer *mix;
    uint32_t rate;
    CarNitrous nos[2];
    float nos_bus;
    int nos_on, nos_bank, nos_voice[2], nos_fading;
    uint64_t nos_elapsed, nos_release_elapsed;
} CarSounds;
static int car_nitrous_parse(CarNitrous *v)
{
    const unsigned char *d=v->bank.file; size_t n=v->bank.file_len;
    if (!d || n<0x40 || memcmp(d,"ABKC",4)) return 0;
    size_t module=mix_u32(d+0x1c);
    if (module>n || n-module<0x4c || d[module+0x24]!=4) return 0;
    size_t t=mix_u32(d+module+0x2c);
    if (t>n || n-t<0x2d8+0x1c) return 0;
    int ids[4];
    for (int i=0;i<4;i++) {
        uint32_t off=mix_u32(d+module+0x3c+i*4);
        if (off>n-t || n-t-off<0x1c) return 0;
        size_t node=t+off, list=mix_u32(d+node+4);
        unsigned selector=mix_u32(d+node+0x14);
        if (list>n || n-list<4) return 0;
        unsigned count=mix_u32(d+list);
        if (!count || count>128 || selector>=count || count>(n-list-4)/12) return 0;
        const unsigned char *entry=d+list+4+selector*12;
        uint32_t id=mix_u32(entry+4);
        if (mix_u32(entry)!=0xff00 || mix_u32(entry+8) || !id || id>(unsigned)v->bank.count) return 0;
        ids[i]=(int)id-1;
    }
    const unsigned goff[3]={0x54,0x60,0x1b8};
    for (int i=0;i<3;i++) {
        uint32_t bits=mix_u32(d+t+goff[i]);float f;memcpy(&f,&bits,4);
        v->gain[i]=f*(float)mix_u32(d+t+goff[i]+4);
        if (!isfinite(v->gain[i]) || v->gain[i]<0 || v->gain[i]>1) return 0;
    }
    v->envelope_ms=mix_u32(d+t+0x1a0);v->pitch_ms=mix_u32(d+t+0xfc);
    v->pitch_target=(float)mix_u32(d+t+0x104)/4096.0f;
    v->pitch_base=(float)mix_u32(d+t+0x108)/4096.0f;
    v->pitch_offset=(float)(int32_t)mix_u32(d+t+0x2d4)/4096.0f;
    size_t delay=t+0x254; unsigned rel=d[delay]|(unsigned)d[delay+1]<<8;
    if (rel>n-delay || n-delay-rel<8) return 0;
    v->delay_ms=mix_u32(d+delay+rel+4);
    if (!v->envelope_ms || v->envelope_ms>10000 || !v->pitch_ms || v->pitch_ms>60000 || v->delay_ms>10000 ||
        v->pitch_base<=0 || v->pitch_base>4 || v->pitch_target>4 || v->pitch_offset < -4 || v->pitch_offset>4) return 0;
    for (int i=0;i<4;i++) {
        v->sample_gain[i]=fminf(1.0f,(float)v->bank.samples[ids[i]].sample_volume/127.0f);
        if (!sfx_clip_from_bank(&v->clip[i],&v->bank,ids[i])) return 0;
    }
    v->loaded=1;return 1;
}

static int car_nitrous_mix_parse(const unsigned char *d,size_t n,float *gain)
{
    float engine,output;
    if (!d || n<0x18 || !mix_output_db(d,n,1,0,&engine) || !mix_output_db(d,n,1,4,&output)) return 0;
    size_t base=mix_u32(d+0x14);
    if (base>n || n-base<24) return 0;
    size_t at=mix_u32(d+base+20);
    if (at>n-base) return 0;
    size_t pos=base+at;
    while (pos<=n && n-pos>=4) {
        uint32_t rec=mix_u32(d+pos),count=rec&15u;
        if (rec>>28!=0xe || (rec>>16&255)!=1 || count>(n-pos-4)/4) return 0;
        if ((rec>>8&15)==4) {
            for (unsigned i=0;i<count;i++) {
                uint32_t slot=mix_u32(d+pos+4+i*4);
                if (slot>>28!=0xe) return 0;
                if ((slot>>16&255)==0) {
                    *gain=powf(10.0f,(output-engine+(float)(int16_t)slot/100.0f)/20.0f);
                    return isfinite(*gain) && *gain>=0 && *gain<=2;
                }
            }
            return 0;
        }
        pos+=4*(count+1);
    }
    return 0;
}
static int car_load_nitrous_mix(CarSounds *g,const char *root)
{
    char path[1024];
    if (snprintf(path,sizeof path,"%s/SOUND/MIXMAPS/MAPOUTPUT.mxb",root)>=(int)sizeof path) return 0;
    FILE *f=n2_data_fopen(path,"rb");if (!f) return 0;
    if (fseek(f,0,SEEK_END)) { fclose(f);return 0; }
    long len=ftell(f);
    if (len<64 || len>1024*1024 || fseek(f,0,SEEK_SET)) { fclose(f);return 0; }
    unsigned char *data=malloc((size_t)len);if (!data) { fclose(f);return 0; }
    int ok=fread(data,1,(size_t)len,f)==(size_t)len && car_nitrous_mix_parse(data,(size_t)len,&g->nos_bus);
    free(data);fclose(f);return ok;
}

static float car_clamp01(float v) { return v != v ? 0.0f : v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

static float car_nitrous_gain(float setting,float authored,float envelope,float sample)
{
    unsigned q=(unsigned)(car_clamp01(setting)*32767.0f+.5f);
    unsigned value=(unsigned)(authored*(float)q*car_clamp01(envelope)+.5f);
    return (float)(value>>8)/127.0f*sample;
}
static void car_nitrous_update(CarSounds *g,int active,int variant,int frames,float master)
{
    int requested=variant!=0;
    int on=active && g->nos[requested].loaded;
    if (on && (!g->nos_on || requested!=g->nos_bank)) {
        for (int i=0;i<2;i++) { sfx_stop(g->mix,g->nos_voice[i]);g->nos_voice[i]=0; }
        g->nos_bank=requested;g->nos_elapsed=g->nos_release_elapsed=0;g->nos_fading=0;
        CarNitrous *v=&g->nos[requested];
        float setting=car_clamp01(master*g->nos_bus);
        sfx_play(g->mix,&v->clip[0],car_nitrous_gain(setting,v->gain[0],1,v->sample_gain[0]),1,0);
    } else if (!on && g->nos_on) {
        CarNitrous *v=&g->nos[g->nos_bank];
        float setting=car_clamp01(master*g->nos_bus);
        sfx_play(g->mix,&v->clip[1],car_nitrous_gain(setting,v->gain[1],1,v->sample_gain[1]),1,0);
        g->nos_fading=1;g->nos_release_elapsed=0;
    }
    g->nos_on=on;
    if (!on && !g->nos_fading) return;
    CarNitrous *v=&g->nos[g->nos_bank];
    uint64_t delay=(uint64_t)v->delay_ms*g->rate/1000;
    uint64_t env=(uint64_t)v->envelope_ms*g->rate/1000;
    uint64_t pitchspan=(uint64_t)v->pitch_ms*g->rate/1000;
    float setting=car_clamp01(master*g->nos_bus);
    for (int i=0;i<2;i++) {
        uint64_t lag=i?delay:0;
        if (g->nos_elapsed<lag) continue;
        uint64_t age=g->nos_elapsed-lag;
        float a=car_clamp01((float)age/(float)env);
        if (!on && g->nos_release_elapsed>lag) {
            uint64_t held=g->nos_elapsed-g->nos_release_elapsed;
            a=car_clamp01((float)held/(float)env) *
              (1.0f-car_clamp01((float)(g->nos_release_elapsed-lag)/(float)env));
        }
        float pitch=v->pitch_base+v->pitch_target*car_clamp01((float)age/(float)pitchspan)+(i?v->pitch_offset:0);
        if (!sfx_active(g->mix,g->nos_voice[i]) && (on || a>0))
            g->nos_voice[i]=sfx_play(g->mix,&v->clip[i+2],0,pitch,1);
        sfx_set(g->mix,g->nos_voice[i],car_nitrous_gain(setting,v->gain[2],a,v->sample_gain[i+2]),pitch);
    }
    g->nos_elapsed+=(unsigned)frames;
    if (!on) {
        g->nos_release_elapsed+=(unsigned)frames;
        if (g->nos_release_elapsed>=env+delay) {
            for (int i=0;i<2;i++) { sfx_stop(g->mix,g->nos_voice[i]);g->nos_voice[i]=0; }
            g->nos_fading=0;
        }
    }
}


static inline void car_sounds_reset(CarSounds *g)
{
    if (!g) return;
    sfx_stop_all(g->mix);
    g->nos_on=g->nos_bank=g->nos_fading=g->nos_voice[0]=g->nos_voice[1]=0;
    g->nos_elapsed=g->nos_release_elapsed=0;
}
static inline void car_sounds_destroy(CarSounds *g)
{
    if (!g) return;
    sfx_player_destroy(g->mix);
    for (int i=0;i<2;i++) {
        for (int k=0;k<4;k++) sfx_clip_free(&g->nos[i].clip[k]);
        sfx_bank_close(&g->nos[i].bank);
    }
    free(g);
}
static inline CarSounds *car_sounds_create(const char *root,uint32_t rate)
{
    if (!root || !rate) return NULL;
    CarSounds *g=calloc(1,sizeof *g);
    if (!g) return NULL;
    g->rate=rate;
    g->mix=sfx_player_create(rate);
    if (!g->mix) { free(g);return NULL; }
    if (car_load_nitrous_mix(g,root)) {
        const char *path[2]={"SOUND/NOS/Nitrous_00_MB.abk","SOUND/NOS/Nitrous_01_MB.abk"};
        for (int i=0;i<2;i++) {
            char name[1024];
            int n=snprintf(name,sizeof name,"%s/%s",root,path[i]);
            if (n>=0 && n<(int)sizeof name && sfx_bank_open_file(&g->nos[i].bank,name))
                car_nitrous_parse(&g->nos[i]);
        }
    }
    return g;
}
/* volume is master times effects options; output is additive mono PCM. */
static inline void car_sounds_render(CarSounds *g,int active,int variant,float volume,int16_t *out,int n)
{
    if (!g || !out || n<=0) return;
    float master=car_clamp01(volume);
    if (!master) { car_sounds_reset(g); return; }
    int offset=0;
    while (offset<n) {
        unsigned span=(unsigned)(n-offset);
        if (active || g->nos_on || g->nos_fading) {
            unsigned step=64u-(unsigned)(g->nos_elapsed%64u);
            if (span>step) span=step;
            if (g->nos_on || g->nos_fading) {
                const CarNitrous *v=&g->nos[g->nos_bank];
                uint64_t delay=(uint64_t)v->delay_ms*g->rate/1000;
                if (g->nos_elapsed<delay && span>delay-g->nos_elapsed) span=(unsigned)(delay-g->nos_elapsed);
                if (!active && g->nos_fading && g->nos_release_elapsed<delay && span>delay-g->nos_release_elapsed)
                    span=(unsigned)(delay-g->nos_release_elapsed);
            }
        }
        car_nitrous_update(g,active,variant,(int)span,master);
        sfx_mix_s16(g->mix,out+offset,(int)span);
        offset+=(int)span;
    }
}
#endif
