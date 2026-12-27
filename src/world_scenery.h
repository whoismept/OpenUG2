#ifndef WORLD_SCENERY_H
#define WORLD_SCENERY_H
#include "world_group_reader.h"

/* Conservative load-time preview, NOT decoded retail activation flags.
 * Exclusive numeric event closures are suppressible. Isolated race previews
 * also omit career-only and demo-only closures. Career free roam selects its
 * named stage group; open free roam omits these closures. Unknown
 * and shared memberships retain their previous behavior. */
typedef struct {
    uint16_t section, row, flags;
    unsigned char membership, checked;
} WGSelected;
typedef struct { WGSelected *items; size_t count; int hidden; } WGSelection;   /* hidden: the placement flag of the other direction */
enum { WG_EVENT=1, WG_OTHER=2, WG_ACTIVE=4, WG_KNOCKDOWN=8 };
/* Placement flags of what stands in one direction of a race only: every start and finish graphic is there
 * twice, <event>_FW_StartFinGraphic with 0x04 and <event>_BW_StartFinGraphic with 0x08, and nothing else has them. */
enum { WG_FLAG_FORWARD=0x04, WG_FLAG_BACKWARD=0x08 };
/* An event number with this bit is that race driven backward. */
#define WG_RUN_BACKWARD 0x10000
static int wg_scenery_event(int event) { return event>0?event&0xffff:event; }

/* Runtime policy remains deliberately narrower than retail semantics. Open
 * free roam hides exclusive race, career and demo placements.
 * A requested preview keeps its explicit selection. A live race selects its
 * OWN authored group. Career-only and demo-only closures are omitted in an
 * isolated retail race, since they otherwise block its authored course.
 * Stage selection is project policy, not decoded activation flags.
 *
 * Measured on STREAML4RG event 4701 (M160): 4827 group placements are loaded,
 * only 77 of them belong to BARRIERS_4701, and foreign-exclusive placements
 * including two other events' start/finish gantries sit at 0.00 m from 4701's
 * own 0x34148 racing line.
 *
 * A positive request with no own group retains common/unknown memberships;
 * it does not activate other events' exclusive placements. */
static int wg_runtime_selection(int preview_set,int preview_event,int race_event) {
    if(preview_set)return preview_event;
    return race_event>0?race_event:-1;
}

static int wg_numeric_id(const char *p) {
    if(!p || !*p)return 0;
    unsigned n=0;
    for(;*p;p++) {
        if(*p<'0'||*p>'9'||n>6553)return 0;
        n=n*10+(unsigned)(*p-'0');
    }
    return n>0&&n<=65535?(int)n:0;
}
static int wg_event_id(const char *name) {
    if(!strncmp(name,"BARRIERS_",9))return wg_numeric_id(name+9);
    if(!strncmp(name,"PLAYER_BARRIERS_",16))return wg_numeric_id(name+16);
    return 0;
}
static int wg_isolated_closure(const char *name) {
    /* L4RA's demo-exclusive panels cross the supported 4001 road, and the
       career-stage sheets (200 m tall) cross 12420->12421. Races and free roam
       drop both; use group ownership, not mesh names/coordinates. */
    return !strcmp(name,"BARRIERS_DEMO") ||
        (!strncmp(name,"BARRIERS_CAREER",15) &&
         (wg_numeric_id(name+15)>0 || !strcmp(name+15,"0")));
}
/* Stage named by an authored career closure group, else -1. */
static int wg_career_stage(const char *name) {
    if(strncmp(name,"BARRIERS_CAREER",15))return -1;
    if(!strcmp(name+15,"0"))return 0;
    int n=wg_numeric_id(name+15);
    return n?n:-1;
}
/* Selection: 0 unchanged, -1 open, -2-stage for career stages 0..4,
 * positive values keep the existing race selection. */
/* Does this bundle author a group for the requested event? Free roam (-1) and
 * "unchanged" (0) are always answerable, so only a positive id is looked up.
 * Absence is an authoring fact, NOT a malformed table: the caller uses this to
 * tell the two apart instead of treating both as a load failure. */
static int wg_event_group_present(const WGTable *table,int event) {
    if(!table)return 0;
    if(event<=0)return 1;
    event=wg_scenery_event(event);
    for(size_t p=0;p<table->group_bytes;) {
        const unsigned char *g=table->groups+p;
        uint32_t refs=wg_u32(g+48);
        if(wg_event_id((const char *)g+8)==event)return 1;
        p+=(size_t)((52ULL+2ULL*refs+3)&~3ULL);
    }
    return 0;
}
static int wg_selected_cmp(const void *aa,const void *bb) {
    const WGSelected *a=aa,*b=bb;
    if(a->section!=b->section)return a->section<b->section?-1:1;
    return (a->row>b->row)-(a->row<b->row);
}
static int wg_selection_open(const WGTable *table,int event,WGSelection *out) {
    memset(out,0,sizeof *out);
    if(event < -6 || event > 0x1ffff || (event>0 && !wg_scenery_event(event)))return 0;
    if(event>0)out->hidden=event&WG_RUN_BACKWARD?WG_FLAG_FORWARD:WG_FLAG_BACKWARD;
    event=wg_scenery_event(event);
    size_t n=table->override_count;
    WGSelected *items=n?calloc(n,sizeof *items):NULL;
    if(n&&!items)return 0;
    for(size_t i=0;i<n;i++) {
        const unsigned char *r=table->overrides+8*i;
        items[i].section=wg_u16(r);items[i].row=wg_u16(r+2);items[i].flags=wg_u16(r+4);
    }
    for(size_t p=0;p<table->group_bytes;) {
        const unsigned char *g=table->groups+p;
        int id=wg_event_id((const char *)g+8);
        unsigned bits=event && (id || wg_isolated_closure((const char *)g+8))?WG_EVENT:WG_OTHER;
        if(!strcmp((const char *)g+8,"SMOKEABLE"))bits|=WG_KNOCKDOWN;
        if(id>0&&id==event)bits|=WG_ACTIVE;
        if(event<=-2 && wg_career_stage((const char *)g+8)==-2-event)bits|=WG_ACTIVE;
        uint32_t refs=wg_u32(g+48);
        for(uint32_t j=0;j<refs;j++)items[wg_u16(g+52+2*(size_t)j)].membership|=(unsigned char)bits;
        p+=(size_t)((52ULL+2ULL*refs+3)&~3ULL);
    }
    if(n>1)qsort(items,n,sizeof *items,wg_selected_cmp);
    for(size_t i=1;i<n;i++)if(!wg_selected_cmp(items+i-1,items+i)){free(items);return 0;}
    out->items=items;out->count=n;return 1;
}
static const WGSelected *wg_selection_find(const WGSelection *s,unsigned section,unsigned row) {
    if(!s||!s->count||section>65535||row>65535)return NULL;
    WGSelected key={0};key.section=(uint16_t)section;key.row=(uint16_t)row;
    return bsearch(&key,s->items,s->count,sizeof *s->items,wg_selected_cmp);
}
static int wg_selection_visible(const WGSelection *s,unsigned section,unsigned row) {
    const WGSelected *i=wg_selection_find(s,section,row);
    if(i && (i->flags&(WG_FLAG_FORWARD|WG_FLAG_BACKWARD))==s->hidden && s->hidden)return 0;
    return !i || !(i->membership&WG_EVENT) || (i->membership&(WG_OTHER|WG_ACTIVE));
}
#endif
