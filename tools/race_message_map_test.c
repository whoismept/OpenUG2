/* Synthetic catalog and authored-screen checks for race messages. */
#include "race_message_map.h"
#include <assert.h>
#include <stdlib.h>

static unsigned char record[296];
static int missing_texture, missing_text, screen_ready = 1, long_text;
static const UgFace *face_current;
int ug_bundle_read(const char *p, UgBuf *b, char *e, size_t n) { (void)p; (void)e; (void)n; b->data = malloc(1); b->len = 1; return b->data != NULL; }
void ug_buf_free(UgBuf *b) { free(b->data); }
int ug_chunks_walk(const uint8_t *b, size_t n, UgChunkFn fn, void *u, char *e, size_t en) {
    (void)b; (void)n; (void)e; (void)en;
    UgChunkRef c = {0}; c.id = 0x34201; c.payload = record; c.size = sizeof record; fn(u, &c); return 1;
}
uint32_t ug_hash_upper(const char *s) { uint32_t h=0; while (*s) h=h*33+(unsigned char)*s++; return h; }
int gv_texture(const UgAssets *a, uint32_t k) { (void)a; (void)k; return !missing_texture; }
int ug_assets_add_textures(UgAssets *a, const char *p) { (void)a; (void)p; return 0; }
const char *ug_strtab_get(const UgStrTab *t, uint32_t h) { (void)t; (void)h; return missing_text ? NULL : "unit"; }
int ug_scene_find_name(const UgScene *s, uint32_t name) {
    for (int i=0; i<s->n; i++) if (s->nodes[i].obj->name_hash == name) return i;
    return -1;
}
int gv_set_text(GvScreen *s, uint32_t h, const char *text) {
    int i=ug_scene_find_name(&s->scene,h); if (i<0) return 0; s->scene.nodes[i].text_override=text; return 1;
}
int gv_screen_ready(const GvScreen *s) { (void)s; return screen_ready; }
const UgFace *ug_text_face(void) { return face_current; }
void ug_text_set_face(const UgFace *f) { face_current=f; }
void ug_text_layout(UgTextLayout *l, const char *s, float w, float leading, UgGlyphMode m) {
    (void)s; (void)w; (void)leading; (void)m; memset(l,0,sizeof *l); l->height=long_text ? 1000 : 10;
}
void ug_text_layout_free(UgTextLayout *l) { (void)l; }
int main(void) {
    record[138] = 0x06; record[139] = 0x10; record[140] = 7; record[152] = 0x78; record[153] = 0x10;
    RaceMapTrackRead read={4102,0,0,0}; UgChunkRef chunk={0}; chunk.id=0x34201; chunk.payload=record; chunk.size=sizeof record;
    assert(race_map_track_chunk(&read,&chunk) && read.matches==1 && read.length==4216);
    race_map_track_chunk(&read,&chunk); assert(read.matches==2);
    read=(RaceMapTrackRead){7,0,0,0}; race_map_track_chunk(&read,&chunk); assert(!read.matches);
    chunk.size--; read=(RaceMapTrackRead){4102,0,0,0}; race_map_track_chunk(&read,&chunk); assert(read.bad);
    UgTexture texture={0}; UgAssets a={0}; a.tex.t=&texture; a.tex.n=1; strcpy(a.language,"French");
    RaceMapData data; assert(race_map_prepare(&a,4102,1,12345,0,&data));
    assert(!strcmp(data.distance,"2,635 unit") && !strcmp(data.purse,"12 345"));
    record[152] = 0x54; record[153] = 0x18;
    strcpy(a.language,"German"); assert(race_map_prepare(&a,4102,1,12345,1,&data));
    assert(!strcmp(data.distance,"3,892 unit") && !strcmp(data.purse,"12.345"));
    missing_texture=1; assert(!race_map_prepare(&a,4102,1,12345,0,&data)); missing_texture=0;
    missing_text=1; assert(!race_map_prepare(&a,4102,1,12345,0,&data)); missing_text=0;
    uint32_t names[]={0x0ab77dfa,0x5998d5c9,0x038283ae,0x15e1351b,0x080c9daa,0xb54b81a7,0xfeced617,0x2c167533,0xde075b62,0x0f365871,0x949f4946,0x949f4947,1,2};
    UgFngObject obj[14]={0}; UgNode node[14]={0}; UgFace face={0}; GvScreen s={0};
    s.scene.nodes=node; s.scene.n=14;
    for (int i=0;i<14;i++) { obj[i].name_hash=names[i]; node[i].obj=&obj[i]; node[i].face=&face; node[i].parent=-1; }
    obj[8].max_width=440; node[8].props.w[UG_P_SIZE]=1;
    for (int i=12;i<14;i++) { obj[i].type=UG_OBJ_IMAGE; node[i].parent=i-2; node[i].we=(float)(i-12)*100; node[i].wf=100; node[i].wa=node[i].wd=1; node[i].props.w[UG_P_SIZE]=40; node[i].props.w[UG_P_SIZE+1]=20; }
    assert(race_map_bind(&s,&a,1,"kind","distance","purse","body"));
    assert(node[9].tex_override==1 && !strcmp(node[3].text_override,"kind"));
    UgRect bounds; assert(race_map_button_bounds(&s.scene,1,1,&bounds) && ug_rect_hit(bounds,100,100));
    assert(race_map_button(0,0)==race_map_button(1,1));
    screen_ready=0; assert(!race_map_bind(&s,&a,1,"kind","distance","purse","body")); screen_ready=1;
    long_text=1; assert(!race_map_bind(&s,&a,1,"kind","distance","purse","long body")); long_text=0;
    obj[9].name_hash=0; assert(!race_map_bind(&s,&a,1,"kind","distance","purse","body"));
    puts("race_message_map_test: PASS"); return 0;
}
