/* Immediate race awards. STYLE-01 */
#ifndef OPENUG2_STYLE_RACE_H
#define OPENUG2_STYLE_RACE_H
#include "style_points.h"

typedef struct {
    StyleState row[STYLE_ROW_COUNT];
    int best, event, active, banked;
    double elapsed;
} StyleRace;
typedef struct { int row; StyleEvent event; } StyleRaceAward;

static inline StyleRaceAward style_race_step(StyleRace *s,const StyleConfig *config,
        unsigned mode,int enabled,int running,int event,double elapsed,
        int position,int entrants,float speed) {
    StyleRaceAward out={0};
    if(!s)return out;
    if(!enabled || !isfinite(elapsed) || elapsed<0) { *s=(StyleRace){0};return out; }
    if(!s->active || s->event!=event || elapsed<s->elapsed) {
        *s=(StyleRace){.active=1,.event=event};
    }
    s->elapsed=elapsed;
    if(!running)return out;
    int row=0;
    if(style_head_start(1,entrants,elapsed,position,speed))row=24;
    else row=style_gain_position(1,elapsed,position,&s->best);
    const StyleRow *r=style_config_row(config,row,mode);
    if(!row || !r)return out;
    StyleEvent e=style_immediate(&s->row[row],r,1);
    if(!e.phase)return out;
    if(e.delta>0 && s->banked<=INT_MAX-e.delta)s->banked+=e.delta;
    out.row=row;out.event=e;return out;
}

typedef struct { uint32_t key; const char *text; } StyleLanguageLookup;
static int style_language_chunk(const unsigned char *data,uint32_t tag,long begin,long end,void *ctx) {
    StyleLanguageLookup *q=ctx;
    if(tag!=0x39000u)return !!(tag&0x80000000u);
    if(end-begin<16)return 0;
    const unsigned char *p=data+begin;size_t n=(size_t)(end-begin);
    uint32_t hdr=asset_chunk_u32(p),count=asset_chunk_u32(p+4),tab=asset_chunk_u32(p+8),area=asset_chunk_u32(p+12);
    if((hdr!=0x10 && hdr!=0x20) || n<(size_t)hdr+4+512 ||
       asset_chunk_u32(p+hdr)!=256 || (uint64_t)tab+(uint64_t)count*8>n || area>=n)return 0;
    for(uint32_t i=0;i<count;i++) {
        const unsigned char *entry=p+tab+(size_t)i*8;
        if(asset_chunk_u32(entry)!=q->key)continue;
        uint32_t off=asset_chunk_u32(entry+4);
        if((uint64_t)area+off>=n)return 0;
        const char *str=(const char *)p+area+off;
        if(memchr(str,0,n-area-off))q->text=str;
        return 0;
    }
    return 0;
}
static inline const char *style_language_text(const unsigned char *data,size_t len,uint32_t key) {
    StyleLanguageLookup q={.key=key};
    if(!data || len>LONG_MAX || !asset_chunks_walk(data,0,(long)len,style_language_chunk,&q))return NULL;
    return q.text;
}
#endif
