#include "fe_worldmap_city.h"
#include "ugui/ugui_bundle.h"
#include <limits.h>

/* A shop of this type has been entered: by type and stage in older careers, by name since. */
static int city_type_found(const ShopProgress *g,const ShopCareer *c,int type) {
    if(type<0||type>=8)return 0;
    if(g->found[type]>=0)return 1;
    for(int i=0;i<c->nshop;i++)if((g->shops>>i&1u) && c->shop[i].type==type)return 1;
    return 0;
}
int fwm_city_icons(FeMapIcon *out,int cap,const ShopSite *sites,int nsites,
                   const ShopProgress *progress,const ShopCareer *career,
                   const int *offers,const float (*pos)[3],int noffers) {
    if(!out||cap<=0||!progress||!career)return 0;
    int n=0;
    static const char *const shop_labels[SHOP_KINDS]={"MINIMAP_BODY",NULL,"MINIMAP_GRAPHICS",
        "MINIMAP_PERFORMANCE","MINIMAP_CARLOT","MINIMAP_GARAGE"};
    static const char *const event_labels[6]={"QR_CIRCUIT","QR_SPRINT","QR_STREET_CROSS",NULL,"QR_DRAG","QR_DRIFT"};
    /* Every shop of a type shows once one of them was entered. */
    for(int i=0;sites && i<nsites && n<cap;i++) {
        int k=sites[i].kind;
        if(k<0||k>=SHOP_KINDS||!sites[i].icon||!city_type_found(progress,career,shop_retail_type(k)))continue;
        FeMapIcon q={.x=sites[i].pos[0],.y=sites[i].pos[1],.kind=FWM_ICON_SHOP,
            .id=(uint32_t)i,.label_key=shop_labels[k]?shop_hash(shop_labels[k]):0xa4e5ee6cu,
            .texture_key=shop_hash(shop_kinds[k].icon)};
        for(int a=0;a<3;a++)q.rgb[a]=(unsigned char)(255*shop_kinds[k].rgb[a]);
        if(isfinite(q.x)&&isfinite(q.y))out[n++]=q;
    }
    /* Only the host's already offered, non-hidden races. No unlock calculation. */
    for(int i=0;offers && pos && i<noffers && n<cap;i++) {
        int at=offers[i];if(at<0||at>=career->nev||at>=SHOP_CAREER_EVENTS)continue;
        const ShopCareerEvent *ev=&career->ev[at];
        const char *name=career_mode_icon(ev);
        if(ev->hidden || !name)continue;
        FeMapIcon q={.x=pos[i][0],.y=pos[i][1],.kind=FWM_ICON_EVENT,
            .id=ev->hash,.label_key=shop_hash(ev->mode==0 && ev->kind==SHOP_RACE_URL?"QR_URL":event_labels[ev->mode]),
            .texture_key=shop_hash(name),.rgb={255,204,64}};
        if(isfinite(q.x)&&isfinite(q.y))out[n++]=q;
    }
    return n;
}

/* Walk bounded leaf chunks before handing effect records to the existing parser. */
typedef struct CityRead { ShopSite *sites; int n; } CityRead;
static int city_chunk(void *user,const UgChunkRef *c) {
    CityRead *r=user;
    if(c->id!=0x35020u)return 0;
    if((uint64_t)c->size+16 <= LONG_MAX)
        r->n=shop_sites_from_effects(c->hdr,(long)c->size+8,r->sites,r->n,SHOP_MAX_SITES);
    return 1;
}

int fwm_city_snapshot(const char *root,const char *const *regions,int nregions,
                      FeMapIcon *out,int cap,const ShopSite *fallback,int nfallback,
                      const ShopProgress *progress,const ShopCareer *career,
                      const int *offers,const float (*pos)[3],int noffers) {
    ShopSite sites[SHOP_MAX_SITES];
    int n=fallback && nfallback>0?(nfallback<SHOP_MAX_SITES?nfallback:SHOP_MAX_SITES):0;
    if(n)memcpy(sites,fallback,(size_t)n*sizeof *sites);
    for(int r=0;root && regions && r<nregions;r++) {
        char path[768],error[160];UgBuf data={0};
        if(!regions[r] || snprintf(path,sizeof path,"%s/TRACKS/STREAM%s.BUN",root,regions[r])>=(int)sizeof path)continue;
        if(ug_bundle_read(path,&data,error,sizeof error))
        {
            CityRead read={sites,n};
            ug_chunks_walk(data.data,data.len,city_chunk,&read,error,sizeof error);
            n=read.n;
        }
        ug_buf_free(&data);
    }
    return fwm_city_icons(out,cap,sites,n,progress,career,offers,pos,noffers);
}
