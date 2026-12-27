/* Optional installed-data counts. Never writes to the supplied directory. */
#include "drag_shift_rules.h"
#include "hud_race.h"
#include "race.h"
#include "asset_chunks.h"
#include "ugui/ugui_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *read_data(const char *root,const char *name,size_t *len) {
    char path[2048];
    if(snprintf(path,sizeof path,"%s/%s",root,name)>=(int)sizeof path)return NULL;
    FILE *f=fopen(path,"rb");if(!f)return NULL;
    if(fseek(f,0,SEEK_END)){fclose(f);return NULL;}
    long n=ftell(f);
    if(n<=0 || n>16*1024*1024 || fseek(f,0,SEEK_SET)){fclose(f);return NULL;}
    unsigned char *data=malloc((size_t)n);
    if(!data || fread(data,1,(size_t)n,f)!=(size_t)n){free(data);fclose(f);return NULL;}
    fclose(f);*len=(size_t)n;return data;
}
int main(void) {
    const char *root=getenv("OPENUG2_DATA");
    if(!root || !*root){puts("SKIP: OPENUG2_DATA unset");return 0;}
    size_t n=0;unsigned char *d=read_data(root,"LANGUAGES/English.bin",&n);
    if(!d){puts("SKIP: English language file unavailable");return 0;}
    UgStrTab tab={0};char error[128];int loaded=0;
    for(size_t at=0;at+8<=n;) {
        uint32_t size=asset_chunk_u32(d+at+4);
        if(size>n-at-8)break;
        if(asset_chunk_u32(d+at)==0x39000)
            loaded=ug_strtab_load(&tab,d+at,size+8,error,sizeof error);
        at+=8+size;
    }
    free(d);if(!loaded){puts("FAIL: language table invalid");return 1;}
    const char *labels[]={"HUD_SHIFT_SHORT","HUD_SHIFT_GOOD","HUD_SHIFT_PERFECT","HUD_SHIFT_OVER"};
    int captions=0;
    for(int k=0;k<4;k++) {
        const char *text=ug_strtab_get(&tab,ug_hash_upper(labels[k]));
        if(text && !strcmp(text,rr_drag_grade_text(k+1)))captions++;
    }
    printf("matching shift captions: %d/4\n",captions);ug_strtab_free(&tab);
    d=read_data(root,"GLOBAL/InGameDrag.bun",&n);
    if(!d){puts("SKIP: drag HUD file unavailable");return 0;}
    HaPackage p={0};
    int loaded_hud=hud_race_package_read(d,n,hud_race_package(N2_RACE_DRAG),&p);
    free(d);if(!loaded_hud){puts("FAIL: drag HUD package invalid");return 1;}
    int banners=0;
    for(size_t k=0;k<p.count;k++)
        if(p.nodes[k].kind==HA_KIND_TEXT &&
           p.nodes[k].name==hud_race_field_key(N2_RACE_DRAG,HR_BANNER))banners++;
    printf("drag banner text nodes: %d\n",banners);ha_free(&p);
    return captions==4 && banners==1?0:1;
}
