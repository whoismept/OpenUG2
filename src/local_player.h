/* Local race host adapter. Included after the main host's car and camera helpers.
 * Player two occupies opponent slot zero, sharing drawing and vehicle contacts.
 * This first slice keeps a covered Street X course resident for the whole race. */
#ifndef OPENUG2_LOCAL_PLAYER_H
#define OPENUG2_LOCAL_PLAYER_H
#include "split_view.h"

typedef struct LocalPlayer {
    int active, view;
    uint32_t source;
    Stage1Drive drive;
    Stage5WorldSource ground;
    PhysSurface surface;
    GameCam camera;
    float body_ride, center[2], radius;
    float rain_lens,rain_time;
    float road[4][4];int roads,road_next,road_tick,lost;
    SvResults results;
    Hud *hud;
} LocalPlayer;
static LocalPlayer g_p2;

static void lp_stop(CxInput *input) {
    input->drive_sources=0;
    hud_free(&g_p2.hud);
    memset(&g_p2,0,sizeof g_p2);
}
/* Pads are assigned once at the grid. With two pads, the second is player two;
 * with one, it is player two and player one keeps the left keyboard. A device
 * that only looks like a joystick, such as a keyboard receiver, is no pad. */
static uint32_t lp_source(const CxInput *input) {
    uint32_t found=0;
    for (int i=0,n=0;i<CB_MAX_PADS;i++) if (cx_pad_playable(input,i)) {
        found=CX_SRC_PAD(i);
        if (++n==2) break;
    }
    return found?found:CX_SRC_RIGHT_KEYS;
}
static int lp_prepare(CxInput *input,const char *root,const char *name,
                      const CarSwitchCandidate *visual,AiCar *car,const N2Path *path,
                      const WorldResident *resident,const Stage5WorldSource *source) {
    lp_stop(input);
    if (!resident || !source->scene || !visual->gpu || !sv_course_covered(path->xy,path->n,resident->center,resident->radius-567)) return 0;
    LocalPlayer *p=&g_p2;
    long len=0;unsigned char *data=load_global_car_data(root,&len);
    DrvCar engine;ResCar resistance;BrkCar brakes;LatCar lateral;CtCar contacts;BodyCar body;
    int valid=data && stage1_car_read(data,len,name,&engine) && stage2_car_read(data,len,name,&resistance) &&
        stage3_car_read(data,len,name,&brakes) && stage4_car_read(data,len,name,&lateral) &&
        stage5_car_read(data,len,name,&contacts) && stage5_body_car_read(data,len,name,&body);
    p->ground=(Stage5WorldSource){source->scene,source->collision,&p->drive,&car->ride,&car->ride_ready};
    if (valid) valid=!stage1_drive_init(&p->drive,&engine,&resistance,0) &&
        !stage3_drive_brakes(&p->drive,&brakes,0,0) &&
        !stage4_drive_lateral(&p->drive,&lateral,1/lat_inertia(engine.mass,lateral.dimensions),0) &&
        !stage5_drive_contacts(&p->drive,&contacts,stage5_world_query,&p->ground) &&
        !stage5_drive_body(&p->drive,&body,1,0,0);
    CamCarData camera;cam_car_data_default(&camera);
    if (data) cam_car_data_load(data,len,name,&camera);
    free(data);
    if (!valid) { lp_stop(input); return 0; }
    p->hud=hud_init(root);
    if (!p->hud) { lp_stop(input); return 0; }
    p->source=lp_source(input);
    input->drive_sources=CX_SRC_LEFT_KEYS | ((CX_SRC_ALL & ~CX_SRC_KEYBOARD) & ~p->source);
    p->surface=PHYS_SURF_ROAD;
    p->body_ride=ai_body_ride(&visual->profile,visual->body_floor,&visual->wheel,1);
    memcpy(p->center,resident->center,sizeof p->center);p->radius=resident->radius-467;
    memset(&p->camera,0,sizeof p->camera);cam_init(&p->camera.cam);cam_set_car(&p->camera.cam,&camera);
    cam_set_requested(&p->camera.cam,CAM_FAR);
    p->camera.render_before=p->camera.cam;
    sv_results_init(&p->results);
    car->vel[0]=car->vel[1]=car->spd=0;
    stage1_drive_reset(&p->drive,car->vel,car->head);
    p->active=1;
    printf("Two players: player 2 drives %s, source 0x%x; player 1 WASD, player 2 arrows or assigned controller\n",name,(unsigned)p->source);
    return 1;
}
static int lp_inside(float pos[3],const float vel[2]) {
    if (!g_p2.active || sv_inside_next(pos,vel,g_p2.center,g_p2.radius-10)) return 1;
    /* Stop just inside the boundary so the next tick can steer or reverse. */
    float x=pos[0]-g_p2.center[0],y=pos[1]-g_p2.center[1],distance=hypotf(x,y);
    if (distance>g_p2.radius-11 && isfinite(distance)) {
        float k=(g_p2.radius-11)/distance;
        pos[0]=g_p2.center[0]+x*k;pos[1]=g_p2.center[1]+y*k;
    }
    return 0;
}
/* Returns true when the event belongs to player two. Pause remains global. */
static int lp_event(const CxInput *input,const SDL_Event *event,uint32_t edges,int paused) {
    if (!g_p2.active) return 0;
    int key=event->type==SDL_KEYDOWN || event->type==SDL_KEYUP;
    int owned=(key && g_p2.source==CX_SRC_RIGHT_KEYS && cx_split_key(event->key.keysym.scancode,1)) ||
        (!key && cx_event_source(input,event)==g_p2.source);
    if (!owned) return 0;
    int camera=(edges & (1u<<CB_ACT_CAMERA)) ||
        (event->type==SDL_KEYDOWN && !event->key.repeat && cx_split_key(event->key.keysym.scancode,1)==CB_ACT_CAMERA);
    if (camera && !paused) cam_set_requested(&g_p2.camera.cam,g_p2.camera.cam.requested==CAM_FAR?CAM_CLOSE:CAM_FAR);
    return 1;
}
/* Player two's input must not release player one's held touch controls. */
static int lp_touch_event(const CxInput *input,const SDL_Event *event) {
    if (!g_p2.active) return 1;
    if (event->type==SDL_KEYDOWN || event->type==SDL_KEYUP)
        return !(g_p2.source==CX_SRC_RIGHT_KEYS && cx_split_key(event->key.keysym.scancode,1));
    if (event->type==SDL_JOYAXISMOTION || event->type==SDL_CONTROLLERAXISMOTION) {
        SDL_JoystickID id=event->type==SDL_JOYAXISMOTION?event->jaxis.which:event->caxis.which;
        for (int i=0;i<CB_MAX_PADS;i++)
            if (input->joy[i] && SDL_JoystickInstanceID(input->joy[i])==id)
                return g_p2.source!=CX_SRC_PAD(i);
        return 1;
    }
    return cx_event_source(input,event)!=g_p2.source;
}
static int lp_lost(const CxInput *input,const SDL_Event *event) {
    return g_p2.active && event->type==SDL_JOYDEVICEREMOVED && cx_event_source(input,event)==g_p2.source;
}
static void lp_step(AiCar *car,AiRace *driver,const AiTrafficWorld *world,
                    const CxInput *input,const Uint8 *keys,int allowed,int state) {
    if (!g_p2.active || state!=1) return;
    if (driver->progress.finished) { car->vel[0]=car->vel[1]=car->spd=0;return; }
    LocalPlayer *p=&g_p2;
    if (driver->progress.lap<1) world_race_begin(&driver->progress,car->pos[0],car->pos[1]);
    float pedal=allowed?cx_throttle_src(input,keys,p->source):0;
    float steer=allowed?cx_steer_src(input,keys,p->source):0;
    int brake=!allowed || cx_action_down_src(input,keys,CB_ACT_HANDBRAKE,p->source);
    if (!lp_inside(car->pos,car->vel)) {
        car->vel[0]=car->vel[1]=car->spd=0;
        stage1_drive_reset(&p->drive,car->vel,car->head);pedal=steer=0;brake=1;
    }
    float old[3];memcpy(old,car->pos,sizeof old);
    p->drive.session=drive_session_local(1,0);
    stage1_drive_step(&p->drive,car->pos,car->vel,&car->head,&car->spd,pedal,steer,brake,
        &p->surface,&car->vehicle,car->ride_ready?&car->ride:NULL);
    int rails=0;
    float box[6]={-car->half_length,-car->half_width,0,car->half_length,car->half_width,car->height};
    float dz=car->ride_ready && !car->ride.contact_mask?(car->ride.vz-PHYS_RIDE_G/PHYS_TICKRATE)/PHYS_TICKRATE:0;
    int walls=world_body_walls_move(world->scene,old,car->pos,car->vel,car->head,box,car->pos[2]+.05f,
        car->pos[2]+car->height,dz,world->obst,world->obstz,world->nobst,world->obstsrc,NULL,0,NULL,&rails);
    if (walls || rails) {
        car->spd=car->vel[0]*cosf(car->head)+car->vel[1]*sinf(car->head);
        stage5_body_host_correction(&p->drive,car->pos,car->vel);
    }
    if (p->drive.dynamic_initialized) { stage5_export_ride(&p->drive,car->pos,&car->ride);car->ride_ready=1; }
    car->steer=steer;car->braking=pedal<0 || brake;
    memcpy(car->wheel_steer,p->drive.wheel_angle,sizeof car->wheel_steer);
    float z=car->pos[2];int ground=world_ground_at(world->scene,car->pos[0],car->pos[1],z,&z);
    if (ground==WSURF_ROAD && car->ride_ready && car->ride.contact_mask) {
        p->lost=0;
        if (++p->road_tick>=30) {
            float *q=p->road[p->road_next];p->road_tick=0;
            p->road_next=(p->road_next+1)%4;if(p->roads<4)p->roads++;
            memcpy(q,car->pos,3*sizeof *q);q[3]=car->head;
        }
    } else p->lost=ground==WSURF_ROAD || ground==WSURF_TERRAIN?0:p->lost<91?p->lost+1:91;
    if (p->roads && (p->lost>90 || car->pos[2]<p->road[(p->road_next+3)%4][2]-15)) {
        const float *q=p->road[p->roads==4?p->road_next:0];
        memcpy(car->pos,q,3*sizeof *q);car->head=q[3];car->vel[0]=car->vel[1]=car->spd=0;
        car->ride_ready=0;p->roads=p->road_next=p->road_tick=p->lost=0;
        stage1_drive_reset(&p->drive,car->vel,car->head);
        driver->progress.px=car->pos[0];driver->progress.py=car->pos[1];driver->progress.havep=1;
    }
}
static void lp_progress(World *world,AiCar *cars,AiRace *drivers,int count,int state,int tick) {
    if (!g_p2.active || state!=1) return;
    world_race_progress_update(&drivers[0].progress,1,cars[0].pos[0],cars[0].pos[1]);
    int other=0;for (int k=1;k<count;k++) other+=drivers[k].progress.finished!=0;
    sv_results_step(&g_p2.results,tick,(const int[2]){world->city.race.finished,drivers[0].progress.finished},other);
    if (drivers[0].progress.finished) cars[0].vel[0]=cars[0].vel[1]=cars[0].spd=0;
}
static void lp_camera(const AiCar *car,const CxInput *input,const Uint8 *keys,int allowed,int reset) {
    if (!g_p2.active) return;
    GameCam *c=&g_p2.camera;
    c->look_back=allowed && cx_action_down_src(input,keys,CB_ACT_LOOK_BACK,g_p2.source);
    cam_set_look_back(&c->cam,c->look_back);
    gamecam_tick(c,car->pos,car->vel,car->head,car->ride_ready?&car->ride:NULL,g_p2.body_ride,0,NULL,reset);
}
static int lp_camera_peer(float eye[3],const AiCar *peer,const float bb[6]) {
    if (!g_p2.view) return 0;
    float dx=peer->pos[0]-eye[0],dy=peer->pos[1]-eye[1],dz=peer->pos[2]-eye[2];
    if (dx*dx+dy*dy+dz*dz>GAMECAM_CAR_RANGE*GAMECAM_CAR_RANGE) return 0;
    float center[3],radius=car_view_sphere(bb,peer->pos,peer->head,center)-GAMECAM_CAR_SPHERE_PAD;
    return cam_raise_over_sphere(eye,center,radius,GAMECAM_CAR_MARGIN);
}
/* World pass borrows camera variables, then restores them before full-window UI. */
typedef struct LocalView {
    int count, height, hidden;
    SvRect rect[2];
    float cam[3],target[3],look[3],matrices[3][16];
    CamPose pose;CamCarFrame frame;
} LocalView;
static void lp_view_begin(LocalView *v,int width,int *height,int hidden,
                           const float cam[3],const float target[3],const float look[3],
                           const CamPose *pose,const CamCarFrame *frame,int enabled) {
    memset(v,0,sizeof *v);v->height=*height;v->hidden=hidden;v->pose=*pose;v->frame=*frame;
    memcpy(v->cam,cam,sizeof v->cam);memcpy(v->target,target,sizeof v->target);memcpy(v->look,look,sizeof v->look);
    v->count=sv_layout(enabled?2:1,width,*height,v->rect);g_p2.view=0;
    if (v->count==2) { *height=v->rect[0].h;rhi_cmd_set_viewport(0,v->height-*height,width,*height); }
}
static int lp_view_next(LocalView *v,int width,int *height,int *hidden,float cam[3],float target[3],float look[3],
                        CamPose *pose,CamCarFrame *frame,const AiCar *car,float alpha,float P[16],float V[16],float MVP[16]) {
    if (v->count<2) return 0;
    if (!g_p2.view) {
        memcpy(v->matrices[0],P,sizeof v->matrices[0]);memcpy(v->matrices[1],V,sizeof v->matrices[1]);memcpy(v->matrices[2],MVP,sizeof v->matrices[2]);
        g_p2.view=1;
        float up[3]={0,0,1};if (car->ride_ready)phys_ride_body_up(&car->ride,car->head,up);
        cam_car_axes(car->head,up,frame);
        for (int i=0;i<3;i++) frame->pos[i]=car->pos[i]+up[i]*g_p2.body_ride;
        cam_render_pose(&g_p2.camera.render_before,&g_p2.camera.cam,frame,alpha,pose);
        for (int i=0;i<3;i++) {cam[i]=pose->eye[i];target[i]=pose->look[i];look[i]=target[i]-cam[i];}
        *hidden=0;
        rhi_cmd_set_viewport(0,0,width,*height);
        return 1;
    }
    memcpy(cam,v->cam,sizeof v->cam);memcpy(target,v->target,sizeof v->target);memcpy(look,v->look,sizeof v->look);
    memcpy(P,v->matrices[0],sizeof v->matrices[0]);memcpy(V,v->matrices[1],sizeof v->matrices[1]);memcpy(MVP,v->matrices[2],sizeof v->matrices[2]);
    *pose=v->pose;*frame=v->frame;*hidden=v->hidden;*height=v->height;g_p2.view=0;
    rhi_cmd_set_viewport(0,0,width,*height);
    return 0;
}
static void lp_hud(Hud *first,const RProg *program,GpuMesh *quad,HudState *state,
                    const WRace *race,const AiCar *player,const AiCar *cars,const AiRace *drivers,int count,int tick,int width,int height) {
    if (!g_p2.active || height<2) { hud_draw(first,program,quad,state,width,height);return; }
    HudState second=*state;
    if (g_p2.results.tick[0]>=0) {state->race_phase=HUD_RACE_FINISHED;state->elapsed_seconds=g_p2.results.tick[0]/PHYS_TICKRATE;state->position=g_p2.results.place[0];}
    state->notice=g_p2.results.tick[0]>=0?"PLAYER 1 FINISHED":state->race_phase==HUD_RACE_RUNNING && state->elapsed_seconds>=.4?"PLAYER 1":NULL;
    second.car_x=cars[0].pos[0];second.car_y=cars[0].pos[1];second.car_heading=cars[0].head;
    second.map_heading_clockwise=M_PI*.5-cars[0].head;
    second.speed_kmh=PHYS_KMH(cars[0].spd);second.rpm=stage1_drive_rpm(&g_p2.drive);
    second.gear=stage1_drive_gear(&g_p2.drive);second.gear_change_in_progress=0;
    second.rpm_redline=g_p2.drive.drivetrain.car.shift_rpm;second.rpm_maximum=g_p2.drive.drivetrain.car.max_rpm;
    second.shift_rpm=second.rpm_redline;second.transmission=HA_TRANSMISSION_AUTOMATIC;
    second.have_nos=second.have_nitro_tank=second.nitro_active=0;
    second.have_money=0;
    second.lap=drivers[0].progress.lap>0?drivers[0].progress.lap:1;
    second.elapsed_seconds=state->race_phase==HUD_RACE_COUNTDOWN?0:(g_p2.results.tick[1]>=0?g_p2.results.tick[1]:tick)/PHYS_TICKRATE;
    second.race_phase=g_p2.results.tick[1]>=0?HUD_RACE_FINISHED:state->countdown_seconds>0 && state->race_phase==HUD_RACE_COUNTDOWN?HUD_RACE_COUNTDOWN:HUD_RACE_RUNNING;
    second.notice=g_p2.results.tick[1]>=0?"PLAYER 2 FINISHED":second.race_phase==HUD_RACE_RUNNING && second.elapsed_seconds>=.4?"PLAYER 2":NULL;
    float mine=world_race_progress_value(&drivers[0].progress,cars[0].pos[0],cars[0].pos[1]);
    second.position=1+(world_race_progress_value(race,player->pos[0],player->pos[1])>mine);
    for (int k=1;k<count;k++) second.position+=world_race_progress_value(&drivers[k].progress,cars[k].pos[0],cars[k].pos[1])>mine;
    if (g_p2.results.tick[1]>=0) second.position=g_p2.results.place[1];
    float opponents[N_RACE_AI*2];opponents[0]=player->pos[0];opponents[1]=player->pos[1];
    for (int k=1;k<count;k++) {opponents[2*k]=cars[k].pos[0];opponents[2*k+1]=cars[k].pos[1];}
    second.opponent_xy=opponents;second.opponent_n=count;second.standing_self=1;
    SvRect rect[2];sv_layout(2,width,height,rect);
    rhi_cmd_set_viewport(0,height-rect[0].h,width,rect[0].h);hud_draw(first,program,quad,state,width,rect[0].h);
    rhi_cmd_set_viewport(0,0,width,rect[1].h);hud_draw(g_p2.hud,program,quad,&second,width,rect[1].h);
    rhi_cmd_set_viewport(0,0,width,height);
}
typedef struct {
    const WRace *race;
    const AiCar *player, *cars;
    const AiRace *drivers;
    int count, tick;
} LocalHudContext;
static void lp_hud_frame_draw(void *user, Hud *hud, const RProg *program, GpuMesh *quad,
                              const HudState *state, int width, int height) {
    LocalHudContext *c = user;
    lp_hud(hud, program, quad, (HudState *)state, c->race, c->player, c->cars,
           c->drivers, c->count, c->tick, width, height);
}

#endif
