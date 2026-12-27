/* Synthetic menu bank: every sample is ten made-up raw EA-XA blocks. */
#include "sfx_fe.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p, 0700)
#endif
#include "sfx_test_bank.h"
static int energy(const int16_t *p, int n) { for (int i=0;i<n;i++) if(p[i]) return 1; return 0; }
static void pump(SfxFe *m, int n) { int16_t out[4096]={0}; while(n>0) { int take=n>4096?4096:n; sfx_fe_render(m,out,take); n-=take; } }
static void check_rate(const char *root, unsigned rate) {
    SfxFe *m=sfx_fe_create(root,rate); assert(m);
    int16_t out[4096]={0};
    assert(sfx_fe_event_voice(m,SFX_FE_MOVE)==14);
    assert(sfx_fe_event_voice(m,SFX_FE_ACCEPT)==9);
    assert(sfx_fe_event_voice(m,SFX_FE_BACK)==8);
    assert(sfx_fe_event_voice(m,SFX_FE_ERROR)==13);
    assert(sfx_fe_event_voice(m,SFX_FE_GPS_CONNECTED)==17);
    assert(sfx_fe_event(m,SFX_FE_GPS_CONNECTED));
    sfx_fe_render(m,out,128); assert(energy(out,128));
    sfx_fe_set_volume(m,0); memset(out,0,sizeof out); sfx_fe_render(m,out,128);
    assert(!energy(out,128) && !sfx_fe_voices(m));
    assert(sfx_fe_event(m,SFX_FE_GPS_CONNECTED));
    sfx_fe_render(m,out,128); assert(!energy(out,128));
    sfx_fe_set_volume(m,1);
    assert(!sfx_fe_event(m,SFX_FE_EVENT_COUNT));
    assert(!sfx_fe_event(m,-1));
    assert(sfx_fe_event(m,SFX_FE_MOVE)); sfx_fe_render(m,out,1);
    assert(out[0]>0 && sfx_fe_voices(m)==1);
    /* Back must be heard even while Move is live. */
    assert(sfx_fe_event(m,SFX_FE_BACK)); sfx_fe_render(m,out+1,1);
    assert(out[1]>out[0]);
    sfx_fe_set_volume(m,0); memset(out,0,sizeof out); sfx_fe_render(m,out,128);
    assert(!energy(out,128) && !sfx_fe_voices(m));
    for (int i=0;i<SFX_FE_QUEUE-1;i++) assert(sfx_fe_event(m,SFX_FE_MOVE));
    assert(!sfx_fe_event(m,SFX_FE_MOVE)); pump(m,1);
    sfx_fe_set_volume(m,1); pump(m,(int)(rate/2));
    assert(sfx_fe_event(m,SFX_FE_MOVE)); memset(out,0,sizeof out); sfx_fe_render(m,out,1);
    /* At 8kHz 640 frames are 80ms; at 48kHz 3840 frames are 80ms. */
    pump(m,(int)(rate*80/1000));
    assert(sfx_fe_event(m,SFX_FE_MOVE)); memset(out,0,sizeof out); sfx_fe_render(m,out,1);
    assert(energy(out,1));
    pump(m,(int)(rate*80/1000));
    sfx_fe_set_volume(m,0.5f); assert(sfx_fe_event(m,SFX_FE_ACCEPT));
    memset(out,0,sizeof out); sfx_fe_render(m,out,1); int half=out[0]; assert(half>0);
    sfx_fe_set_volume(m,NAN); memset(out,0,sizeof out); sfx_fe_render(m,out,1); assert(!out[0]);
    sfx_fe_set_volume(m,2); pump(m,(int)(rate*80/1000)); pump(m,(int)(rate*80/1000));
    assert(sfx_fe_event(m,SFX_FE_ACCEPT)); memset(out,0,sizeof out); sfx_fe_render(m,out,1);
    assert(abs(out[0]-2*half)<=1);
    sfx_fe_render(m,NULL,100); sfx_fe_render(m,out,-1);
    sfx_fe_destroy(m);
}
/* Debounce measures produced audio time, including muted buffers. */
static void check_elapsed_time(const char *root, unsigned rate) {
    SfxFe *m=sfx_fe_create(root,rate); assert(m);
    int16_t out[4096]={0};
    assert(sfx_fe_event(m,SFX_FE_MOVE));
    sfx_fe_render(m,out,(int)(rate*80/1000));
    out[0]=0; assert(sfx_fe_event(m,SFX_FE_MOVE));
    sfx_fe_render(m,out,1); assert(out[0]>0);
    sfx_fe_set_volume(m,0); pump(m,(int)(rate/2));
    sfx_fe_set_volume(m,1);
    out[0]=0; assert(sfx_fe_event(m,SFX_FE_MOVE));
    sfx_fe_render(m,out,1); assert(out[0]>0);
    sfx_fe_destroy(m);
}
int main(int argc,char **argv) {
    char root[512],path[600]; assert(argc==2);
    snprintf(root,sizeof root,"%s/sfx-fe-fixture",argv[1]);
    assert(!sfx_fe_create(NULL,44100)); assert(!sfx_fe_create(root,0));
    assert(!sfx_fe_create("missing-sfx-install",44100));
    fixture(root,path,sizeof path);
    check_rate(root,8000); check_rate(root,48000);
    check_elapsed_time(root,8000); check_elapsed_time(root,48000);
    /* A bank missing selector 18 must keep menu sounds and omit the chime. */
    FILE *bank=fopen(path,"r+b"); assert(bank);
    assert(!fseek(bank,64+128+17*40,SEEK_SET)); assert(fputc(0,bank)!=EOF); assert(!fclose(bank));
    SfxFe *missing=sfx_fe_create(root,44100); assert(missing);
    assert(sfx_fe_event_voice(missing,SFX_FE_MOVE)==14);
    assert(sfx_fe_event_voice(missing,SFX_FE_GPS_CONNECTED)==-1);
    int16_t silent[128]={0}; assert(sfx_fe_event(missing,SFX_FE_GPS_CONNECTED));
    sfx_fe_render(missing,silent,128); assert(!energy(silent,128));
    sfx_fe_destroy(missing);
    assert(remove(path)==0);
    puts("sfx_fe_test: PASS (synthetic bank, 8 and 48 kHz, gates, interruption, mute and gain)");
    return 0;
}
