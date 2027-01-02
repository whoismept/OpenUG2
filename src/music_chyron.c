#include "music_chyron.h"
#include "data_path.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

int chyron_length_class(const char *a,const char *b,const char *c) {
    size_t n=strlen(a), x=strlen(b), y=strlen(c);
    if(x>n)n=x;
    if(y>n)n=y;
    return n<=17?0:n<=35?1:2;
}
/* The install's text pool is usable even when its pointer table is unavailable.
 * Require one unambiguous complete group; never guess names for an unknown file. */
int chyron_parse_songs(ChyronSong *songs, const unsigned char *p, size_t size)
{
    ChyronSong group[CHYRON_SONGS] = {{{{0}}}}, result[CHYRON_SONGS];
    char previous[2][CHYRON_TEXT] = {{0}};
    size_t last = 0;
    int n = 0, found = 0, adjacent = 0;
    if (!songs || !p) return 0;
    for (size_t i = 0; i <= size; ) {
        size_t start = i, len = 0;
        if (i < size) {
            while (i < size && p[i] >= 32 && p[i] != 127) i++;
            len = i - start;
        }
        if (len >= 3 && len < CHYRON_TEXT && i < size && !p[i]) {
            int quoted = p[start] == '"' && p[i-1] == '"';
            if (quoted) {
                if (n && start - last > 512) {
                    if (n == CHYRON_SONGS) { memcpy(result, group, sizeof result); found++; }
                    n = 0;
                }
                if (n < CHYRON_SONGS) {
                    ChyronSong *s = &group[n]; memset(s, 0, sizeof *s);
                    memcpy(s->text[0], p + start, len);
                    if (adjacent) strcpy(s->text[1], previous[1]);
                    if (adjacent > 1) strcpy(s->text[2], previous[0]);
                }
                n++; last = start; adjacent = 0;
            } else {
                if (adjacent) strcpy(previous[0], previous[1]);
                memcpy(previous[1], p + start, len); previous[1][len] = 0;
                adjacent++;
            }
        } else if (len || (i < size && p[i])) adjacent = 0;
        if (i == size) break;
        i++;
    }
    if (n == CHYRON_SONGS) { memcpy(result, group, sizeof result); found++; }
    if (found != 1) return 0;
    for (int i = 0; i < CHYRON_SONGS; i++)
        if (!result[i].text[0][0] || !result[i].text[1][0]) return 0;
    for (int i = 0; i < CHYRON_SONGS; i++) songs[i] = result[CHYRON_SONGS - 1 - i];
    return 1;
}
int chyron_load_songs(ChyronSong songs[CHYRON_SONGS], const char *root)
{
    char path[1024];
    if (!root || snprintf(path, sizeof path, "%s/speed2.exe", root) >= (int)sizeof path) return 0;
    FILE *f = n2_data_fopen(path, "rb"); if (!f) return 0;
    long size = 0;
    if (!fseek(f, 0, SEEK_END)) size = ftell(f);
    if (size <= 0 || size > 64*1024*1024 || fseek(f, 0, SEEK_SET)) { fclose(f); return 0; }
    unsigned char *p = malloc((size_t)size);
    int ok = p && fread(p, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    if (ok) ok = chyron_parse_songs(songs, p, (size_t)size);
    free(p); return ok;
}
int chyron_init(MusicChyron *c,const UgAssets *a,const char *root) {
    memset(c,0,sizeof *c); c->song=-1;c->delay_pending=1;
    if(!chyron_load_songs(c->songs,root))return 0;
    const char *names[]={"Chyron_IG.fng","Chyron_FE.fng"};
    const unsigned hashes[]={0xf5387816,0x11db9e17,0x48097852};
    for(int k=0;k<2;k++) {
        const UgAssetPackage *ap=ug_assets_package(a,names[k]);char err[128];
        if(!ap || !ug_fng_parse(ap->data,ap->len,&c->package[k],err,sizeof err))continue;
        if(!ug_scene_init(&c->scene[k],&c->package[k],&a->strings)){ug_fng_free(&c->package[k]);continue;}
        c->loaded[k]=1;ug_scene_set_assets(&c->scene[k],a);c->scene[k].pc_build=1;
        /* The panel draws equal-depth objects in reverse file order. */
        c->scene[k].tie_reverse=1;
        c->handler[k]=ug_scene_find_name(&c->scene[k],0x47ff4e7c);
        int ok = c->handler[k] >= 0;
        for(int j=0;j<3;j++) {
            c->nodes[k][j]=ug_scene_find_name(&c->scene[k],hashes[j]);
            if(c->nodes[k][j]<0 || !c->scene[k].nodes[c->nodes[k][j]].obj->is_text) ok=0;
        }
        for(int j=0;j<c->scene[k].n;j++) {
            UgNode *n=&c->scene[k].nodes[j];
            if(n->obj->type==UG_OBJ_TEXT && (!n->face || !n->face->tex || n->face->procedural ||
                !ug_texlib_pixels((UgTexLib *)&a->tex, n->face->tex-1))) ok=0;
            if((n->obj->type==UG_OBJ_IMAGE || n->obj->type==UG_OBJ_SIMPLEIMAGE) && !n->tex && !n->untextured) ok=0;
        }
        if(!ok){ug_scene_free(&c->scene[k]);ug_fng_free(&c->package[k]);c->loaded[k]=0;}
    }
    return c->loaded[0] && c->loaded[1];
}
void chyron_free(MusicChyron *c){for(int i=0;i<2;i++)if(c->loaded[i]){ug_scene_free(&c->scene[i]);ug_fng_free(&c->package[i]);}memset(c,0,sizeof *c);}
static void animate(MusicChyron *c,int exit_animation){
    static const char *names[2][3]={{"SHORT","MID","LONG"},{"SHORT_GO","MID_GO","LONG_GO"}};
    ChyronSong *s=&c->songs[c->song];int n=chyron_length_class(s->text[0],s->text[1],s->text[2]);
    UgScene *scene=&c->scene[c->mode];
    for(int i=0;i<3;i++) {
        const unsigned char *p=(const unsigned char *)s->text[i]; char *out=c->display[i];
        while(*p) { unsigned ch=*p++; if(ch>=128) *out++=(char)(0xc0 | (ch>>6)); *out++=(char)(ch<128 ? ch : 0x80 | (ch&63)); }
        *out=0; scene->nodes[c->nodes[c->mode][i]].text_override=c->display[i];
    }
    ug_scene_start_script(scene,c->handler[c->mode],ug_hash(names[exit_animation][n]));
}
static int reset_scene(MusicChyron *c,int mode) {
    UgScene *scene=&c->scene[mode]; const UgAssets *assets=scene->assets;
    ug_scene_free(scene);
    if(!ug_scene_init(scene,&c->package[mode],&assets->strings))return 0;
    ug_scene_set_assets(scene,assets);scene->pc_build=1;scene->tie_reverse=1;ug_scene_update(scene,0);
    return 1;
}
void chyron_update(MusicChyron *c,int song,unsigned serial,int frontend,float seconds){
    int mode=!!frontend;if(!isfinite(seconds) || seconds<0)seconds=0; if(seconds>.1f)seconds=.1f;
    if(song<0 || song>=CHYRON_SONGS){c->state=0;c->seen=0;return;}
    if(!c->seen || serial!=c->serial){
        c->seen=1;c->serial=serial;c->song=song;c->mode=mode;c->elapsed=0;
        c->state=song>=0 && song<CHYRON_SONGS && c->loaded[mode]?1:0;
        if(c->state && !reset_scene(c,mode))c->state=0;
    } else if(c->state && c->mode!=mode) {
        c->mode=mode;
        if(!c->loaded[mode] || !reset_scene(c,mode))c->state=0;
        else if(c->state>=2){animate(c,c->state==3); ug_scene_update(&c->scene[mode],c->elapsed*1000);}
    }
    /* Consume the initial delay once, then start the exit after the hold. */
    if(c->state==1){c->elapsed+=seconds;if(!c->delay_pending || c->elapsed>=4.0f){c->delay_pending=0;c->elapsed=0;c->state=2;animate(c,0);}}
    else if(c->state==2){c->elapsed+=seconds;if(c->elapsed>=7.2f){c->state=3;c->elapsed=0;animate(c,1);}}
    else if(c->state==3){c->elapsed+=seconds;if(c->elapsed>=2.0f){c->state=0;return;}}
    if(c->state>=2)ug_scene_update(&c->scene[c->mode],seconds*1000);
}
void chyron_draw(MusicChyron *c,UgCtx *ctx,UgCanvas *cv){if(c->state>=2)ug_scene_draw(&c->scene[c->mode],ctx,cv);}
