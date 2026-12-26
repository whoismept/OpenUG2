/* Optional signal and archive consistency checks using the player's files. */
#include "music.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int fails;
#define CHECK(c,...) do{if(!(c)){fails++;printf("FAIL: ");printf(__VA_ARGS__);printf("\n");}}while(0)
int main(int argc,char**argv){
    if(argc<2 || !argv[1][0]){puts("music data: SKIP (set MUSIC_DATA)");return 0;}
    MusicFile m;
    if(!music_open(&m,argv[1])){printf("music data: FAIL (%s)\n",m.error);return 1;}
    CHECK(m.nstreams==43,"streams %d (expected 43)",m.nstreams);
    CHECK(m.nsongs==27,"songs %d (expected 27)",m.nsongs);
    /* Optional consistency check against the supported archive. */
    CHECK(music_song_stream(&m,1)==3,"song 1 stream %d",music_song_stream(&m,1));
    CHECK(m.stream_len[3]/32000==207,"stream 3 length %u s",m.stream_len[3]/32000);
    int rate=0,ch=0; MusicStream *s=music_stream_open(&m,0,&rate,&ch);
    CHECK(s!=NULL,"stream 0 open");
    if(!s){music_close(&m);return 1;}
    CHECK(rate==32000&&ch==2,"rate %d ch %d",rate,ch);
    int want=rate*10; int16_t *pcm=malloc(sizeof(int16_t)*(size_t)want*2);
    if (!pcm) { music_stream_close(s); music_close(&m); return 1; }
    int got=music_stream_read(s,pcm,want);
    CHECK(got==want,"decoded %d of %d frames",got,want);
    double e=0,c=0; long clip=0;
    for(int i=0;i<got*2;i++){e+=(double)pcm[i]*pcm[i];if(pcm[i]==32767||pcm[i]==-32768)clip++;}
    for(int i=0;i+2<got*2;i+=2)c+=(double)pcm[i]*pcm[i+2];
    double rms=got?sqrt(e/(got*2)):0, corr=e>0?c/(e/2):0;
    printf("music_test: %d frames, rms %.0f, lag1 corr %.3f, clipped %ld\n",got,rms,corr,clip);
    CHECK(rms>300,"rms %.0f too low (silence)",rms);
    CHECK(corr>0.8,"lag-1 correlation %.3f: not music",corr);
    CHECK(clip<got/100,"clipped %ld",clip);
    music_stream_close(s);
    /* Check every selectable song, rather than only the unused opening stream. */
    for (int song = 0; song < m.nsongs; song++) {
        s = music_stream_open(&m, music_song_stream(&m, song), &rate, &ch);
        CHECK(s != NULL, "song %d open", song);
        if (!s) continue;
        int start = music_stream_read(s, pcm, rate);
        CHECK(start == rate, "song %d decoded %d of %d startup frames", song, start, rate);
        music_stream_close(s);
    }
    free(pcm);music_close(&m);
    printf("music_test: %s\n",fails?"FAIL":"PASS");return fails?1:0;}
