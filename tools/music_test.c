/* Invented archive and PCM; no player files needed. */
#include "music.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <process.h>
#define getpid _getpid
#define rmdir _rmdir
#define unlink _unlink
#define mkdir(path, mode) _mkdir(path)
#else
#include <unistd.h>
#endif

static void le(uint8_t *p, unsigned v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8*i)); }
static void be(uint8_t *p, unsigned v) { for (int i = 0; i < 4; i++) p[3-i] = (uint8_t)(v >> (8*i)); }
static void bits(uint8_t *p, size_t *at, unsigned v, int n)
{ for (int i = n-1; i >= 0; i--, (*at)++) if ((v >> i) & 1u) p[*at/8] |= (uint8_t)(128u >> (*at%8)); }
static void granule(uint8_t *p, size_t *at, int index)
{
    bits(p,at,0,8); bits(p,at,3,2); bits(p,at,2,2); bits(p,at,3,2); bits(p,at,0,2); bits(p,at,(unsigned)index,1);
    if (index) bits(p,at,0,4);
    bits(p,at,0,24); bits(p,at,0,24); bits(p,at,0,11);
    *at = (*at + 7) & ~(size_t)7;
}
static void save(const char *path, uint8_t *d, size_t n)
{ FILE *f = fopen(path,"wb"); assert(f); assert(fwrite(d,1,n,f)==n); assert(!fclose(f)); }
int main(void)
{
    uint8_t packed[64] = {0}, frame[1500]; size_t at=0, pos=0;
    granule(packed,&at,0); granule(packed,&at,1);
    int n = music_ea_frame(packed,at/8,&pos,frame,sizeof frame);
    assert(n > 0 && pos == at && frame[0] == 255);
    pos=0; assert(music_ea_frame(packed,at/8,&pos,frame,4)==-1);
    pos=0; assert(music_ea_frame(packed,1,&pos,frame,sizeof frame)==0);
    char root[128], dir[256], path[512];
    unsigned attempt = 0;
    for (;;) {
        snprintf(root, sizeof root, "build/music-fixture-%ld-%u", (long)getpid(), attempt++);
        if (!mkdir(root, 0700)) break;
        assert(errno == EEXIST && attempt < 1000);
    }
    snprintf(dir,sizeof dir,"%s/SDATA",root); assert(!mkdir(dir,0700));
    snprintf(path,sizeof path,"%s/sdat.viv",dir);
    uint8_t d[512] = {0};
    memcpy(d,"BIG4",4); be(d+4,sizeof d); be(d+8,2); be(d+12,80);
    be(d+16,128); be(d+20,98); strcpy((char*)d+24,"pfdata/MusicSFx.mus");
    be(d+44,256); be(d+48,84); strcpy((char*)d+52,"pfdata/MusicSFx.mpf");
    uint8_t *mus=d+128;
    memcpy(mus,"SCHl",4); le(mus+4,33); memcpy(mus+8,"PT\0\0",4);
    uint8_t tags[] = {0x82,1,2,0x84,2,0x7d,0,0xa0,1,0x17,0xff};
    memcpy(mus+12,tags,sizeof tags);
    memcpy(mus+33,"SCDl",4); le(mus+37,57); le(mus+41,8);
    mus[53]=0xee; mus[54]=0; mus[55]=8;
    for (int i=0;i<16;i++) { mus[58+2*i]=0x12; mus[59+2*i]=(uint8_t)i; }
    memcpy(mus+90,"SCEl",4); le(mus+94,8);
    uint8_t *mpf=d+256; memcpy(mpf,"xDFP",4); mpf[32]=9; mpf[34]=14;
    mpf[36]=1; memcpy(mpf+38,"\x20\0\0\x10\x10\x04",6);
    le(mpf+80,1);
    save(path,d,sizeof d);
    MusicFile m; assert(music_open(&m,root)); assert(m.nstreams==1 && m.nsongs==1);
    assert(music_song_stream(&m,0)==0 && music_song_stream(&m,-1)==-1);
    int rate,ch; MusicStream *s=music_stream_open(&m,0,&rate,&ch); assert(s && rate==32000 && ch==2);
    int16_t pcm[32]={0}; assert(music_stream_read(s,pcm,16)==8);
    for (int i=0;i<16;i++) assert(pcm[i]==0x1200+i);
    assert(!music_stream_read(s,pcm,16)); music_stream_close(s); music_close(&m);
    /* Archive-relative seeks must not wrap at 4 GiB. */
    assert(music_open(&m,root));
    m.mus_off = UINT32_MAX - 127; m.mus_size = 512; m.stream_off[0] = 256;
    assert(!music_stream_open(&m,0,&rate,&ch)); music_close(&m);
    /* MPF units must be checked before narrowing, not after wrapping. */
    le(mpf+76, 1u<<25); save(path,d,sizeof d); assert(music_open(&m,root));
    assert(!m.stream_len[0]); music_close(&m); le(mpf+76, 0);
    le(mpf+80, 0x80000001u); save(path,d,sizeof d); assert(music_open(&m,root));
    assert(!m.stream_len[0]); music_close(&m); le(mpf+80, 1);
    /* The compressed path must decode an invented silent MPEG frame, too. */
    uint8_t original[sizeof d]; memcpy(original, d, sizeof d);
    mus[14] = 1;
    unsigned packet_size = 28 + (unsigned)(at / 8);
    le(mus + 37, packet_size); le(mus + 41, 1152);
    memcpy(mus + 53, packed, at / 8);
    memset(mus + 53 + at / 8, 0, 8); /* Harmless packet padding. */
    memcpy(mus + 33 + packet_size, "SCEl", 4); le(mus + 37 + packet_size, 8);
    be(d + 20, 41 + packet_size);
    save(path,d,sizeof d); assert(music_open(&m,root));
    s=music_stream_open(&m,0,&rate,&ch); assert(s && ch==1);
    int16_t silence[1152]; memset(silence, 1, sizeof silence);
    assert(music_stream_read(s,silence,1152)==1152);
    for (int i=0;i<1152;i++) assert(!silence[i]);
    music_stream_close(s); music_close(&m);
    memcpy(d, original, sizeof d);
    /* Incomplete raw samples and zero-length audio packets stop cleanly. */
    mus[55]=9; save(path,d,sizeof d); assert(music_open(&m,root));
    s=music_stream_open(&m,0,&rate,&ch); assert(s && !music_stream_read(s,pcm,16));
    music_stream_close(s); music_close(&m); mus[55]=8;
    le(mus+41,0); save(path,d,sizeof d); assert(music_open(&m,root));
    s=music_stream_open(&m,0,&rate,&ch); assert(s && !music_stream_read(s,pcm,16));
    music_stream_close(s); music_close(&m); le(mus+41,8);
    /* Bad channels, oversized packet, and invalid MPF node bounds fail cleanly. */
    mus[14]=3; save(path,d,sizeof d); assert(music_open(&m,root));
    assert(!music_stream_open(&m,0,&rate,&ch)); music_close(&m); mus[14]=2;
    le(mus+41,0xffffffffu); save(path,d,sizeof d); assert(music_open(&m,root));
    s=music_stream_open(&m,0,&rate,&ch); assert(s); assert(!music_stream_read(s,pcm,16)); music_stream_close(s); music_close(&m);
    mpf[32]=255; mpf[33]=255; save(path,d,sizeof d); assert(music_open(&m,root)); assert(!m.nsongs); music_close(&m);
    /* Truncated directories must not leave a partially indexed archive open. */
    be(d+8, 3); save(path, d, 74);
    assert(!music_open(&m,root) && !m.f);
    be(d+8, 2);
    /* Zero streams closes the file, including for direct callers. */
    memset(mus, 0, 98); save(path,d,sizeof d);
    assert(!music_open(&m,root) && !m.f);
    assert(!unlink(path)); assert(!rmdir(dir)); assert(!rmdir(root));
    assert(!music_open(&m,"build/no-such-music-data")); music_close(&m);
    puts("music decoder: PASS"); return 0;
}
