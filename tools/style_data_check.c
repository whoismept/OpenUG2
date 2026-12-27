/* Optional check against the player's installed data, without opening a window. */
#include "style_race.h"
#include "hud_asset.h"
#include "hud_race.h"
#include "race.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned char *read_file(const char *root,const char *name,long *length) {
    char path[4096];snprintf(path,sizeof path,"%s/%s",root,name);
    FILE *f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));
    *length=ftell(f);assert(*length>0);rewind(f);
    unsigned char *data=malloc((size_t)*length);assert(data);
    assert(fread(data,1,(size_t)*length,f)==(size_t)*length);fclose(f);return data;
}
static void layout(const char *root,const char *file,int kind,int fallback) {
    long n;unsigned char *data=read_file(root,file,&n);HaPackage p={0};
    assert(hud_race_package_read(data,(size_t)n,hud_race_package(kind),&p));
    unsigned found=0;
    for(size_t i=0;i<p.count;i++) {
        HaNode *node=&p.nodes[i];
        int a=node->name==0x27754c7fu,b=node->name==0x15d0e247u;
        int f=node->name==0x565f28aeu;
        if(!(fallback?f:a||b))continue;
        assert(node->valid && node->kind==2 && node->resource<p.resource_count);
        assert(p.resources[node->resource].kind==2 && p.resources[node->resource].name);
        assert(isfinite(node->size[0]) && node->size[0]>0 && isfinite(node->size[1]) && node->size[1]>0);
        if(fallback)assert(node->parent<0);
        float zero[3]={0},position[3];ha_point(&p,i,zero,position,0);
        assert(isfinite(position[0]) && isfinite(position[1]));
        found|=fallback?3:a?1:2;
    }
    assert(found==3);ha_free(&p);free(data);
}
int main(int argc,char **argv) {
    if(argc!=2){fprintf(stderr,"usage: style_data_check DATA_ROOT\n");return 2;}
    long n;unsigned char *data=read_file(argv[1],"GLOBAL/GLOBALB.BUN",&n);StyleConfig cfg;
    assert(style_config_read(&cfg,data,(size_t)n));free(data);
    data=read_file(argv[1],"LANGUAGES/English.bin",&n);
    const int rows[]={24,29,30,31,32};
    for(size_t i=0;i<sizeof rows/sizeof rows[0];i++) {
        const StyleRow *row=&cfg.row[rows[i]];
        assert(!row->timed && row->modes && style_language_text(data,(size_t)n,row->language));
    }
    free(data);
    layout(argv[1],"GLOBAL/InGameRace.bun",N2_RACE_CIRCUIT,0);
    layout(argv[1],"GLOBAL/InGameDrag.bun",N2_RACE_DRAG,0);
    layout(argv[1],"GLOBAL/InGameRace.bun",N2_RACE_STREETX,1);
    puts("style_data_check: PASS");return 0;
}
