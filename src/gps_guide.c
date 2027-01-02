/* Suppress inherited parser indentation diagnostics while including headers. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include "gps_guide.h"
#include "gps_retail.h"
#include "gps_satellite.h"
#define GPS_MARKER_NO_GPU
#include "gps_marker.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include <SDL.h>
#include <limits.h>

struct GpsGuide {
    GpsRetailNetwork network;
    SDL_Thread *thread;
    SDL_mutex *mutex;
    SDL_cond *wake;
    unsigned generation;
    int quit, job, ready, pending, selected, retail, capture;
    GpsRetailPoint start, goal;
    int selection;              /* the career stage's closures the route was asked for */
    CareerRoads closures;       /* copied with each request: the worker never reads World */
    GpsRetailRoute result;
    size_t result_expanded;
    GpsSatellite satellite;
    double result_ms;
    float xy[2*8192];
    int path[8192], count;
    GpsRouteState progress;
    GpsRouteSample sample;
    float target[2], bearing, retry_seconds;
    int visible;
    int through;                /* this route passes a closed road */
    const float *city;
    int mode;
};

static int display_ms(double ms) {
    return ms>=INT_MAX ? INT_MAX : ms>0 ? (int)ms : 0;
}

static int solve_thread(void *arg) {
    GpsGuide *g=arg;
    SDL_LockMutex(g->mutex);
    while (!g->quit) {
        while (!g->job && !g->quit) SDL_CondWait(g->wake,g->mutex);
        if (g->quit) break;
        GpsRetailPoint start=g->start,goal=g->goal;
        CareerRoads closures=g->closures;
        unsigned generation=g->generation;
        g->job=0;
        SDL_UnlockMutex(g->mutex);
        GpsRetailRoute route={0};
        Uint64 begin=SDL_GetPerformanceCounter();
        size_t expanded=0;
        gps_retail_branch_search(&g->network,start,goal,0,&closures,&route,&expanded);
        double ms=1000.0*(SDL_GetPerformanceCounter()-begin)/SDL_GetPerformanceFrequency();
        SDL_LockMutex(g->mutex);
        if (generation==g->generation && !g->quit) {
            gps_retail_route_free(&g->result);
            g->result=route; memset(&route,0,sizeof route);
            g->result_expanded=expanded; g->result_ms=ms; g->ready=1; SDL_CondSignal(g->wake);
        }
        gps_retail_route_free(&route);
    }
    SDL_UnlockMutex(g->mutex);
    return 0;
}

GpsGuide *gps_guide_create(const char *root, int capture) {
    GpsGuide *g=calloc(1,sizeof *g);
    if (!g) return NULL;
    g->capture=capture;
    char path[1100];
    snprintf(path,sizeof path,"%s/ROUTESL4RA/RoutesFreeRoam.bin",root?root:"");
    if (root && gps_retail_load(&g->network,path)) {
        g->mutex=SDL_CreateMutex(); g->wake=SDL_CreateCond();
        if (g->mutex && g->wake) g->thread=SDL_CreateThread(solve_thread,"route",g);
        if (!g->thread) {
            if (g->mutex) SDL_DestroyMutex(g->mutex);
            if (g->wake) SDL_DestroyCond(g->wake);
            g->mutex=NULL; g->wake=NULL;
            gps_retail_free(&g->network);
        }
    }
    return g;
}

void gps_guide_free(GpsGuide *g) {
    if (!g) return;
    if (g->thread) {
        SDL_LockMutex(g->mutex); g->quit=1;
        SDL_CondSignal(g->wake); SDL_UnlockMutex(g->mutex);
        SDL_WaitThread(g->thread,NULL);
    }
    if (g->wake) SDL_DestroyCond(g->wake);
    if (g->mutex) SDL_DestroyMutex(g->mutex);
    gps_retail_route_free(&g->result); gps_retail_free(&g->network); free(g);
}

void gps_guide_cancel(GpsGuide *g, DbgState *d) {
    d->gps_n=0; d->gps_request=0; d->gps_xy=NULL; d->gps_path=NULL;
    if (!g) return;
    if (g->mutex) {
        SDL_LockMutex(g->mutex); ++g->generation;
        g->job=g->ready=0; SDL_UnlockMutex(g->mutex);
    }
    g->selected=g->pending=g->count=g->visible=0;
    gps_satellite_clear(&g->satellite);
}

int gps_guide_nearest(const GpsGuide *g, const World *w, const float from[2], const float (*to)[2], int n) {
    const CareerRoads *closures=&w->city.career_roads;
    int near=-1,nearest_open=-1; float air=INFINITY,road=INFINITY;
    for (int i=0;i<n;i++) {
        float d=hypotf(to[i][0]-from[0],to[i][1]-from[1]),length;
        /* The network does not change after loading, so the worker may be reading it too. */
        int open=g && g->thread ? gps_retail_open(&g->network,(GpsRetailPoint){from[0],from[1],0},
                                                  (GpsRetailPoint){to[i][0],to[i][1],0},closures,&length)
                                : world_route_open(w,from,to[i],&length);
        if (open && length<road) { road=length; nearest_open=i; }
        if (d<air) { air=d; near=i; }
    }
    return nearest_open>=0 ? nearest_open : near;
}

/* Whether the way from the car along the route passes a closed road: it does when there is no other. */
static int through_closure(const GpsGuide *g,const float *xy,const CareerRoads *closures) {
    const float *at=(const float[2]){g->progress.solve_x,g->progress.solve_y};
    for (int i=0;i<g->count;i++) {
        const float *next=xy+2*g->path[i];
        if (career_roads_cross(closures,at,next)) return 1;
        at=next;
    }
    return 0;
}

static void request(GpsGuide *g, const World *w, DbgState *d, const float car[3]) {
    gps_satellite_request(&g->satellite,0);
    g->progress=(GpsRouteState){.solve_x=car[0],.solve_y=car[1]};
    g->retry_seconds=0; g->selection=w->city.career_roads.selection;
    if (g->thread && w->city.mode==MODE_FREEROAM) {
        SDL_LockMutex(g->mutex); ++g->generation;
        g->start=(GpsRetailPoint){car[0],car[1],car[2]};
        g->goal=(GpsRetailPoint){g->target[0],g->target[1],0};
        g->closures=w->city.career_roads;
        g->job=1; g->ready=0; g->pending=1;
        SDL_CondSignal(g->wake);
        while (g->capture && !g->ready) SDL_CondWait(g->wake,g->mutex);
        SDL_UnlockMutex(g->mutex);
        g->retail=1; g->count=0; d->gps_n=0;
    } else {
        float distance=0;
        Uint64 begin=SDL_GetPerformanceCounter();
        int start=world_nav_nearest_open(w,car),goal=world_nav_nearest_open(w,g->target);
        if (start<0 || goal<0) { start=world_nav_nearest(w,car[0],car[1]); goal=world_nav_nearest(w,g->target[0],g->target[1]); }
        g->count=world_route(w,start,goal,g->path,8192,&distance);
        gps_satellite_complete(&g->satellite,g->count>0?GPS_RESULT_CONNECTED:
            start<0?GPS_RESULT_UNABLE:GPS_RESULT_NO_PATH);
        g->retail=0; g->through=through_closure(g,w->city.nav,&w->city.career_roads);
        /* Match upstream arrival at the graph destination when no road data is available. */
        if (g->count>0) {
            int last=g->path[g->count-1];
            g->target[0]=w->city.nav[2*last]; g->target[1]=w->city.nav[2*last+1];
        }
        d->gps_ms=display_ms(1000.0*(SDL_GetPerformanceCounter()-begin)/SDL_GetPerformanceFrequency());
        d->gps_dist=distance; d->gps_n=g->count; d->gps_path=g->path; d->gps_xy=NULL;
    }
}

void gps_guide_tick(GpsGuide *g, const World *w, DbgState *d,
                    const float car[3], float speed, float dt) {
    if (!g) return;
    if (!isfinite(car[0]) || !isfinite(car[1]) || !isfinite(car[2]) ||
        !isfinite(speed) || !isfinite(dt)) { gps_guide_cancel(g,d); return; }
    int new_request=d->gps_request;
    /* A region/mode switch must not accept a reply from the previous world.
       Preserve a simultaneous explicit request for the newly active world. */
    if (g->city!=w->city.nav || g->mode!=w->city.mode) {
        gps_guide_cancel(g,d); g->city=w->city.nav; g->mode=w->city.mode;
    }
    if (new_request) {
        gps_guide_cancel(g,d);
        if (!isfinite(d->gps_want_x) || !isfinite(d->gps_want_y)) return;
        g->selected=1; g->target[0]=d->gps_want_x; g->target[1]=d->gps_want_y;
        request(g,w,d,car);
    }
    if (!g->selected) return;
    /* Roads opened or closed, maybe while the worker was busy: its answer no longer holds. */
    if (g->selection!=w->city.career_roads.selection) request(g,w,d,car);
    g->visible=0;
    if (g->pending) {
        GpsRetailRoute route={0}; double ms=0; int ready=0; size_t expanded=0;
        SDL_LockMutex(g->mutex);
        if (g->ready) {
            route=g->result; memset(&g->result,0,sizeof g->result);
            ms=g->result_ms; expanded=g->result_expanded; g->ready=0; ready=1;
        }
        SDL_UnlockMutex(g->mutex);
        if (ready) {
            g->pending=0; g->count=0;
            if (route.count && route.count<8192) {
                for (size_t i=0;i<route.count;i++) {
                    g->xy[2*i]=route.points[i].x; g->xy[2*i+1]=route.points[i].y;
                    g->path[i]=(int)i;
                }
                g->count=(int)route.count;
                g->xy[2*g->count]=g->target[0]; g->xy[2*g->count+1]=g->target[1];
                g->path[g->count]=g->count; ++g->count;
            }
            g->through=through_closure(g,g->xy,&w->city.career_roads);
            gps_satellite_complete(&g->satellite,g->count>0?GPS_RESULT_CONNECTED:
                expanded?GPS_RESULT_NO_PATH:GPS_RESULT_UNABLE);
            d->gps_ms=display_ms(ms); d->gps_dist=route.cost; d->gps_n=g->count;
            d->gps_xy=g->xy; d->gps_path=g->path;
            printf("GPS route: %d nodes, %.0f cost, %.3f ms (worker)\n",g->count,route.cost,ms);
            gps_retail_route_free(&route);
        }
    }
    g->retry_seconds+=fmaxf(0,dt);
    float dx=g->target[0]-car[0],dy=g->target[1]-car[1];
    /* Keep upstream's XY-only arrival rule for its XY-only destinations. */
    if (dx*dx+dy*dy<25*25) { gps_guide_cancel(g,d); return; }
    g->progress.speed=speed;
    g->progress.closures=!g->through ? &w->city.career_roads : NULL;
    const float *xy=g->retail?g->xy:w->city.nav;
    int nn=g->retail?g->count:w->city.nnav;
    int sampled=gps_route_sample(&g->progress,xy,nn,g->path,g->count,car[0],car[1],&g->sample);
    if (sampled) {
        g->bearing=atan2f(g->sample.y-car[1],g->sample.x-car[0]);
        g->visible=g->sample.distance<=GPS_OFF_ROUTE_M;
    }
    float mx=car[0]-g->progress.solve_x,my=car[1]-g->progress.solve_y;
    /* No stationary retry loop. Wrong turns and reversing beyond the last
       projection both leave the remaining route. Keep the destination armed. */
    if (!g->pending && (!sampled || !g->visible) && g->retry_seconds>=0.5f &&
        mx*mx+my*my>=GPS_RETRY_MOVE_M*GPS_RETRY_MOVE_M)
        request(g,w,d,car);
}

void gps_guide_hud(const GpsGuide *g, HudState *s) {
    if (!g) return;
    s->gps_destination_active=g->satellite.active;
    s->gps_satellite_state=gps_satellite_state(&g->satellite,s->racing);
    s->nav_target_x=g->target[0]; s->nav_target_y=g->target[1];
    if (!g->visible || s->racing) return;
    s->nav_active=1; s->nav_bearing=g->bearing;
}

int gps_guide_connected_event(GpsGuide *g, int racing) {
    return g ? gps_satellite_connected_event(&g->satellite,racing) : 0;
}
