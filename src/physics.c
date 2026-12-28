/* physics.c — OpenUG2 Physics module implementation. */
#include <math.h>
#include <assert.h>
#include <string.h>

#include "physics.h"
#include "drag_shift_rules.h"
#include "ai.h"

/* handbrake: rear grip lets go, the lateral velocity survives → drift */
#define HANDBRAKE_GRIP   0.985f
#define HANDBRAKE_DECEL  (5.5f/(PHYS_TICKRATE*PHYS_TICKRATE))
#define REVERSE_SPD_FRAC 0.2f    /* reverse cap ~45 km/h */
#define REVERSE_ACCEL    0.7f    /* reverse thrust vs forward */
#define BRAKE_ACCEL      1.5f    /* braking vs forward thrust: ~10 m/s^2 */
#define COAST_DRAG       0.9994f /* off-throttle engine braking on top of drag */
/* turn authority ramps in by ~35% of top speed then holds — responsive from
 * low speed without getting twitchy/spinny flat out. */
#define TURN_RAMP_FRAC   0.35f
/* ...and eases off toward top speed so 200+ km/h stays stable (NFSU2 cars
 * corner tight at city speed, wide at full tilt) */
#define TURN_HISPD_DROP  0.55f

PhysTune g_phys_tune = { 1.0f, 1.0f, 1.0f, 220.0f };   /* stock defaults */
PhysPropImpactHook g_phys_prop_impact_hook;
PhysWallBuriedHook g_phys_wall_buried_hook;

/* Asphalt: current arcade defaults. */
const PhysSurface PHYS_SURF_ROAD    = { 1.00f, 1.00f, PHYS_FRICTION, PHYS_GRIP, 1.00f };
/* Dirt/grass/hillside: it can still be driven onto and across, but it will not
 * carry the car to road speed and it holds the sideways component far longer,
 * so a hill has to be climbed slowly and slid across instead of railed up. */
const PhysSurface PHYS_SURF_TERRAIN = { 0.55f, 0.50f, 0.99800f,     0.89f,     0.75f };

static float pv_clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

float phys_steer_response(float current, float target) {
    target=pv_clamp(target,-1.0f,1.0f);
    float k=fabsf(target)<0.001f ? 0.18f : 0.14f;
    return current+(target-current)*k;
}

/* ---- sprung ride / four-wheel contact (M130) ------------------------------ */

/* Wheel offsets re-centred on their own centroid, so four equal contact forces
   produce exactly zero pitch and roll torque and a resting car cannot drift. */
static void pr_axes(const PhysRideSupport *s, float ax[4], float ay[4],
                    float *ipitch, float *iroll) {
    float mx = 0, my = 0;
    for (int k = 0; k < 4; k++) { mx += s->ax[k]; my += s->ay[k]; }
    mx *= 0.25f; my *= 0.25f;
    float sp = 0, sr = 0;
    for (int k = 0; k < 4; k++) {
        ax[k] = s->ax[k] - mx; ay[k] = s->ay[k] - my;
        sp += ax[k]*ax[k]; sr += ay[k]*ay[k];
    }
    *ipitch = sp > 1e-4f ? sp : 1e-4f;
    *iroll  = sr > 1e-4f ? sr : 1e-4f;
}

float phys_ride_wheel_z(const PhysRideState *r, const PhysRideSupport *s, int k) {
    float ax[4], ay[4], ip, ir; pr_axes(s, ax, ay, &ip, &ir);
    return r->z + ax[k]*r->pitch + ay[k]*r->roll;
}

void phys_ride_init(PhysRideState *r, const PhysRideSupport *s) {
    memset(r, 0, sizeof *r);
    float ax[4], ay[4], ip, ir; pr_axes(s, ax, ay, &ip, &ir);
    float sum = 0, lo = 1e30f, hi = -1e30f; int n = 0;
    for (int k = 0; k < 4; k++) if (s->valid[k]) {
        sum += s->z[k]; n++;
        if (s->z[k] < lo) lo = s->z[k];
        if (s->z[k] > hi) hi = s->z[k];
    }
    r->z = n ? sum / n : s->z[0];
    (void)lo; (void)hi;
    /* Fit the resting plane. Three coherent contacts are the minimum that
       defines one; below that do not invent a pose out of two points. */
    if (n >= 3) {
        float sp = 0, sr = 0, wp = 0, wr = 0;
        for (int k = 0; k < 4; k++) if (s->valid[k]) {
            float d = s->z[k] - r->z;
            sp += ax[k]*d; wp += ax[k]*ax[k];
            sr += ay[k]*d; wr += ay[k]*ay[k];
        }
        if (wp > 1e-4f) r->pitch = sp / wp;
        if (wr > 1e-4f) r->roll  = sr / wr;
        /* Coherence is judged on the RESIDUAL, not on the raw spread: a car on
           an 8% grade legitimately sees 0.25 m across a 3.1 m wheelbase, and
           that is one plane. A wheel standing on a different layer is not, and
           shows up as a residual no plane can absorb. */
        float res = 0;
        for (int k = 0; k < 4; k++) if (s->valid[k]) {
            float e = s->z[k] - (r->z + ax[k]*r->pitch + ay[k]*r->roll);
            if (e < 0) e = -e;
            if (e > res) res = e;
        }
        float ap = r->pitch < 0 ? -r->pitch : r->pitch;
        float ar = r->roll  < 0 ? -r->roll  : r->roll;
        if (res > PHYS_RIDE_PLANE_SPREAD ||
            ap > fmaxf(PHYS_RIDE_MAXTILT,s->pitch_limit) ||
            ar > fmaxf(PHYS_RIDE_MAXTILT,s->roll_limit)) {
            r->pitch = 0; r->roll = 0;       /* unrelated layers: stay level */
        }
    }
    for (int k = 0; k < 4; k++) {
        if (!s->valid[k]) { r->compression[k] = -PHYS_RIDE_DROOP; continue; }
        r->contact_mask |= 1u << k;
        float c = s->z[k] - (r->z + ax[k]*r->pitch + ay[k]*r->roll);
        if (c >  PHYS_RIDE_BUMP)  c =  PHYS_RIDE_BUMP;
        if (c < -PHYS_RIDE_DROOP) c = -PHYS_RIDE_DROOP;
        r->compression[k] = c;
    }
    /* An unsupported spawn is NOT silently grounded: it starts airborne and
       falls, exactly as a mid-air placement should. */
    r->air_frames = n ? 0 : 1;
}

float phys_ride_reach_down(const PhysRideState *r, float dt) {
    float fall = r->vz < 0 ? -r->vz * dt : 0.0f;
    return PHYS_RIDE_DROOP + fall;
}

float phys_ride_support_vz(const float normal[3], const float vel[2],
                          float old_heading, float heading, float ax, float ay, float dt) {
    if (dt <= 0 || fabsf(normal[2]) < 1e-6f) return 0;
    float dc=cosf(heading)-cosf(old_heading), ds=sinf(heading)-sinf(old_heading);
    float dx=vel[0]+dc*ax-ds*ay, dy=vel[1]+ds*ax+dc*ay;
    return -(normal[0]*dx+normal[1]*dy)/(normal[2]*dt);
}

void phys_ride_step(PhysRideState *r, const PhysRideSupport *s, float dt) {
    const float w    = 6.2831853f * PHYS_RIDE_FREQ;   /* rad/s */
    const float K    = w * w;                          /* 1/s^2 per metre       */
    const float C    = 2.0f * PHYS_RIDE_ZETA * w;      /* 1/s                   */
    float ax[4], ay[4], ip, ir; pr_axes(s, ax, ay, &ip, &ir);

    /* The generic attitude guard must not flatten a real authored incline.
       Preserve its previous attitude in flight; only reachable road normals
       can enlarge the bound while two or more tyres carry load. */
    float pitch_limit=fmaxf(PHYS_RIDE_MAXTILT,fabsf(r->pitch));
    float roll_limit=fmaxf(PHYS_RIDE_MAXTILT,fabsf(r->roll));
    unsigned was = r->contact_mask;
    r->impact = 0.0f;
    r->lift   = 0.0f;

    /* per-wheel compression and force. The +G preload makes zero compression
       the resting equilibrium, so a fully supported car sits exactly on its
       contacts instead of sagging by an invented amount. */
    float force[4] = {0,0,0,0};
    unsigned mask = 0;
    for (int k = 0; k < 4; k++) {
        float wz = r->z + ax[k]*r->pitch + ay[k]*r->roll;
        float wv = r->vz + ax[k]*r->pitch_rate + ay[k]*r->roll_rate;
        if (!s->valid[k]) {                       /* hangs at full droop */
            r->compression[k] = -PHYS_RIDE_DROOP;
            continue;
        }
        float c = s->z[k] - wz;
        if (c < -PHYS_RIDE_DROOP) {      /* tracked, but hanging clear of it */
            r->compression[k] = -PHYS_RIDE_DROOP;
            continue;                    /* no contact, no force: it falls */
        }
        if (c > PHYS_RIDE_BUMP) c = PHYS_RIDE_BUMP;
        r->compression[k] = c;
        /* The damper resists suspension travel, not motion along a slope. */
        force[k] = fmaxf(0.0f,K*c - C*(wv-s->vz[k]) + PHYS_RIDE_G);
        /* A tyre may push on the road, but cannot pull the body down onto a
           crest. An unloaded wheel also supplies no steering/braking grip. */
        if(force[k]>0)mask |= 1u << k;
    }
    r->contact_mask = mask;
    if(mask && (mask & (mask-1))) {
        pitch_limit=fmaxf(pitch_limit,s->pitch_limit);
        roll_limit=fmaxf(roll_limit,s->roll_limit);
    }

    if (!mask) {                                   /* free flight */
        r->vz -= PHYS_RIDE_G * dt;
        r->z  += r->vz * dt;
        /* bleed angular rates so an airborne car cannot tumble without bound */
        r->pitch_rate *= 0.98f; r->roll_rate *= 0.98f;
        r->pitch += r->pitch_rate * dt; r->roll += r->roll_rate * dt;
        r->air_frames++;
    } else {
        /* Landing frame: record the arrival speed for the caller, then let the
           spring and damper absorb it. There is deliberately NO restitution
           term. One used to force vz to 0.25*impact here, AFTER the damper had
           already resolved the frame, so landing energy was handled twice and a
           single 4.4 m/s arrival on a continuous -6% road launched the car into
           a 6-hop, 174-of-180-frame ballistic cycle (M130-R2 case 1). */
        if (!was) r->impact = fmaxf(0.0f,-r->vz);
        float fz = 0, tp = 0, tr = 0;
        for (int k = 0; k < 4; k++) { fz += force[k]; tp += ax[k]*force[k]; tr += ay[k]*force[k]; }
        r->vz         += (fz * 0.25f - PHYS_RIDE_G) * dt;
        r->pitch_rate += (tp / ip) * dt;
        r->roll_rate  += (tr / ir) * dt;
        r->z     += r->vz * dt;
        r->pitch += r->pitch_rate * dt;
        r->roll  += r->roll_rate  * dt;
        r->air_frames = 0;
    }

    if (r->pitch >  pitch_limit) { r->pitch =  pitch_limit; if (r->pitch_rate > 0) r->pitch_rate = 0; }
    if (r->pitch < -pitch_limit) { r->pitch = -pitch_limit; if (r->pitch_rate < 0) r->pitch_rate = 0; }
    if (r->roll  >  roll_limit) { r->roll  =  roll_limit; if (r->roll_rate  > 0) r->roll_rate  = 0; }
    if (r->roll  < -roll_limit) { r->roll  = -roll_limit; if (r->roll_rate  < 0) r->roll_rate  = 0; }

    /* bump stop: no wheel may end the frame compressed past its travel, so the
       body can never settle through a surface it is standing on. */
    float pen = 0, contact_vz = -INFINITY;
    for (int k = 0; k < 4; k++) {
        if (!s->valid[k]) continue;
        float wz = r->z + ax[k]*r->pitch + ay[k]*r->roll;
        float over = (s->z[k] - wz) - PHYS_RIDE_BUMP;
        if (over > 0) contact_vz=fmaxf(contact_vz,s->vz[k]-ax[k]*r->pitch_rate-ay[k]*r->roll_rate);
        if (over > pen) pen = over;
    }
    if (pen > 0) {
        /* Bounded by the travel that produced it: one frame cannot push a valid
           contact further than full bump past its stop, so this can correct a
           penetration but can never lift the body across a surface. Only
           reachable contacts reach this loop, so an out-of-reach deck overhead
           contributes nothing. */
        if (pen > PHYS_RIDE_PEN_MAX) pen = PHYS_RIDE_PEN_MAX;
        /* Cancel closing speed at the supported wheel, preserving downhill travel. */
        r->z += pen; r->lift = pen; r->vz=fmaxf(r->vz,contact_vz);
    }

    /* refresh the reported compressions after the clamp/bump-stop */
    for (int k = 0; k < 4; k++) {
        if (!s->valid[k]) { r->compression[k] = -PHYS_RIDE_DROOP; continue; }
        float wz = r->z + ax[k]*r->pitch + ay[k]*r->roll;
        float c = s->z[k] - wz;
        if (c >  PHYS_RIDE_BUMP)  c =  PHYS_RIDE_BUMP;
        if (c < -PHYS_RIDE_DROOP) c = -PHYS_RIDE_DROOP;
        r->compression[k] = c;
    }
}

void phys_ride_lean(PhysRideState *r, const PhysVehicle *v, float lateral, float dt) {
    if (!r || dt <= 0) return;
    float roll = r->contact_mask
        ? pv_clamp(lateral / PHYS_RIDE_G * 0.040f * (v ? v->roll_load : 1),
                   -0.070f, 0.070f) : 0;
    /* Lean belongs to the body mesh. Applying it as suspension torque can
       unload tyres and launch the car during a flat-road steering reversal. */
    r->body_roll += (roll-r->body_roll)*(1-expf(-12.0f*dt));
}

void phys_ride_up(const PhysRideState *ride,float heading,float up[3]) {
    float co=cosf(heading),sn=sinf(heading),p=sinf(ride->pitch),r=sinf(ride->roll);
    up[0]=-co*p+sn*r;up[1]=-sn*p-co*r;up[2]=1;
    float length=sqrtf(up[0]*up[0]+up[1]*up[1]+1);
    for(int k=0;k<3;k++)up[k]/=length;
}

void phys_ride_body_up(const PhysRideState *ride,float heading,float up[3]) {
    PhysRideState body=*ride;
    body.roll+=body.body_roll;
    phys_ride_up(&body,heading,up);
}

void phys_landing_camera(float *offset,float *velocity,float impact,float dt) {
    if(dt<=0)return;
    *velocity-=fminf(4.0f,fmaxf(0,impact-1.5f)*.45f);
    *velocity+=(-324.0f * *offset-16.0f * *velocity)*dt;
    *offset+=*velocity*dt;
}

PhysVehicle phys_vehicle_from_geometry(float body_len, float body_wid, float body_hgt,
                                       float wheelbase, float track, float tyre_w) {
    PhysVehicle v = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    float vol = body_len * body_wid * body_hgt;
    if (vol > 1e-3f) {
        /* mass/inertia proxy: sqrt so the 16x volume spread across the fleet
           (10.2 to 165.8 m^3) cannot swamp the model before the clamp does */
        float m = sqrtf(PHYS_FLEET_VOLUME / vol);
        v.accel = pv_clamp(m, 0.75f, 1.25f);
        v.brake = pv_clamp(m, 0.75f, 1.25f);
    }
    if (wheelbase > 0.5f)
        v.steer = pv_clamp(PHYS_FLEET_WHEELBASE / wheelbase, 0.80f, 1.20f);
    if (body_hgt > 0.2f && wheelbase > 0.5f)
        v.pitch_load = pv_clamp((body_hgt / wheelbase) /
                                (PHYS_FLEET_HEIGHT / PHYS_FLEET_WHEELBASE),
                                0.70f, 1.40f);
    if (body_hgt > 0.2f && track > 0.5f)
        v.roll_load = pv_clamp((body_hgt / track) /
                               (PHYS_FLEET_HEIGHT / PHYS_FLEET_TRACK),
                               0.70f, 1.40f);
    if (tyre_w > 0.02f && track > 0.5f) {
        /* wider tyre and wider track = less sideways scrub. lat is RETENTION,
           so a grippier car gets a smaller multiplier. */
        float g = sqrtf(PHYS_FLEET_TYREW / tyre_w)
                * powf(PHYS_FLEET_TRACK / track, 0.25f);
        v.lat = pv_clamp(g, 0.90f, 1.10f);
    }
    return v;
}

PhysVehicle phys_vehicle_from_source(const N2PhysicsAttr *a,int power_level,
                                     int transmission_level,float body_hgt,float wheelbase,
                                     float track,float tyre_w) {
    PhysVehicle v=phys_vehicle_from_geometry(0,0,body_hgt,wheelbase,track,tyre_w);
    if(!a)return v;
    power_level=(int)pv_clamp((float)power_level,0,3);
    transmission_level=(int)pv_clamp((float)transmission_level,0,3);
    float peak_power=0,stock_power=0;
    for(int i=0;i<9;i++) {
        float rpm=a->idle_rpm+(a->limiter_rpm-a->idle_rpm)*(float)i/8.0f;
        float base=a->torque[i]*rpm;
        if(base>stock_power)stock_power=base;
        float power=base+(power_level?a->torque_gain[power_level][i]*rpm:0);
        if(power>peak_power)peak_power=power;
    }
    const N2GearboxAttr *stock=a->gearbox, *box=a->gearbox+transmission_level;
    float launch=(box->forward[0]*box->final_drive)/
                 (stock->forward[0]*stock->final_drive);
    /* 850 kN.m*rpm/tonne is the arcade model calibration point. All per-car
       power, mass and transmission values above come from the source record. */
    float stock_accel=pv_clamp(stock_power/a->mass_tonnes/850.0f,.65f,1.35f);
    v.accel=stock_power>0
        ? pv_clamp(stock_accel*peak_power/stock_power*launch,.65f,1.90f)
        : stock_accel;
    v.steer=pv_clamp(a->steer_ratio/1.10f,.70f,1.45f);
    return v;
}

void phys_manual_meter(PhysManual *s,const N2PhysicsAttr *a,float rpm,int gear,int top_gear,float throttle,float dt) {
    if(!s || !a || !isfinite(rpm) || !isfinite(dt) || dt<=0 || a->limiter_rpm<=a->redline_rpm)return;
    s->feedback_seconds=fmaxf(0,s->feedback_seconds-dt);
    if(s->feedback_seconds<=0)s->shift_quality=RR_SHIFT_NONE;
    if(gear>=1 && gear!=s->gear) {   /* graded by the speed the engine had in the gear being left */
        s->shift_quality=s->failed?RR_SHIFT_NONE:rr_drag_grade_value(s->rpm,a->redline_rpm,RR_SHIFT_WINDOW_RPM,s->gear,gear);
        s->feedback_seconds=s->shift_quality?RR_SHIFT_FEEDBACK_SECONDS:0;
        s->gear=gear;
    }
    s->rpm=rpm;
    /* From the red line on the engine heats, fastest at the limiter; below it cools. */
    float over=gear>=top_gear?0:pv_clamp((rpm-a->redline_rpm)/(.95f*(a->limiter_rpm-a->redline_rpm)),0,1);
    s->heat=pv_clamp(s->heat+(over>0 && throttle>0?over*dt/PHYS_HEAT_SECONDS:-dt/PHYS_COOL_SECONDS),0,1);
    if(s->heat>=1)s->failed=1;
}

float phys_manual_step(PhysManual *s,const N2PhysicsAttr *a,int power,int transmission,
                       float radius,float speed,float throttle,int shift,float dt) {
    if(!s || !a || !isfinite(radius) || radius<.05f || !isfinite(speed) ||
       !isfinite(throttle) || !isfinite(dt) || dt<=0)return 0;
    power=(int)pv_clamp(power,0,3);transmission=(int)pv_clamp(transmission,0,3);
    const N2GearboxAttr *box=a->gearbox+transmission;
    if(box->gear_count<1 || box->gear_count>6 || a->limiter_rpm<=a->idle_rpm ||
       box->final_drive<=0 || box->forward[0]<=0)return 0;
    if(s->gear<1)s->gear=1;if(s->gear>box->gear_count)s->gear=box->gear_count;
    s->feedback_seconds=fmaxf(0,s->feedback_seconds-dt);
    if(s->feedback_seconds<=0)s->shift_quality=RR_SHIFT_NONE;
    if(shift && s->shift<=0 && !s->failed) {
        int gear=s->gear+(shift>0?1:-1);
        if(gear>=1 && gear<=box->gear_count){
            /* Sample the outgoing gear at this tick's speed, before the ratio
             * changes. Rejected shifts never create or renew feedback. */
            float rpm=fmaxf(a->idle_rpm,fabsf(speed)*PHYS_TICKRATE*60/
                (6.283185307f*radius)*box->forward[s->gear-1]*box->final_drive);
            s->shift_quality=rr_drag_grade_value(rpm,a->redline_rpm,
                RR_SHIFT_WINDOW_RPM,s->gear,gear);
            s->feedback_seconds=s->shift_quality?RR_SHIFT_FEEDBACK_SECONDS:0;
            s->gear=gear;s->shift=.15f;
        }
    }
    s->shift=fmaxf(0,s->shift-dt);
    float ratio=box->forward[s->gear-1];if(!isfinite(ratio) || ratio<=0)return 0;
    s->rpm=fmaxf(a->idle_rpm,fabsf(speed)*PHYS_TICKRATE*60/(6.283185307f*radius)*ratio*box->final_drive);
    int over=s->rpm>=a->limiter_rpm;
    s->heat=pv_clamp(s->heat+(over && throttle>0 ? dt/1.5f : -dt*.5f),0,1);
    if(s->heat>=1)s->failed=1;
    if(over || s->shift>0 || s->failed)return 0;
    float sample=pv_clamp((s->rpm-a->idle_rpm)/(a->limiter_rpm-a->idle_rpm)*8,0,8);
    int i=(int)sample,j=i<8?i+1:i;float t=sample-i,peak=0;
    for(int k=0;k<9;k++)peak=fmaxf(peak,a->torque[k]+(power?a->torque_gain[power][k]:0));
    float lo=a->torque[i]+(power?a->torque_gain[power][i]:0);
    float hi=a->torque[j]+(power?a->torque_gain[power][j]:0);
    return peak>0 ? pv_clamp((lo+(hi-lo)*t)/peak*ratio/box->forward[0],0,1.5f) : 0;
}

/* Heading per tick at full lock, before the surface's and the car's steering factors. */
static float vehicle_yaw(const PhysVehicle *vh,float speed) {
    if(vh && vh->grip>0) {
        float v=fmaxf(.01f,speed*PHYS_TICKRATE);
        return fminf(v/PHYS_TIGHTEST_M,vh->grip/v)/PHYS_TICKRATE;
    }
    return PHYS_TURN*fminf(1,speed/(PHYS_MAXSPD*TURN_RAMP_FRAC))*(1.0f-TURN_HISPD_DROP*fminf(1,speed/PHYS_MAXSPD));
}

static float chassis_step(float pos[3], float vel[2], float *heading, float *speed,
                    float throttle, float steer, int handbrake,
                    const PhysSurface *sf, const PhysVehicle *vh,int stage1) {
    static const PhysVehicle NEUTRAL = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    if (!sf) sf = &PHYS_SURF_ROAD;
    if (!vh) vh = &NEUTRAL;
    float top = g_phys_tune.top_kmh / 3.6f / PHYS_TICKRATE * sf->topfrac;
    float hf[2] = { cosf(*heading), sinf(*heading) };
    float fwd = vel[0]*hf[0] + vel[1]*hf[1];   /* signed forward speed */
    if (handbrake) throttle = 0; /* hold at rest, including W/S + Space */
    if (!stage1) {
    if (throttle > 0) {
        /* throttle tapers as speed builds: punchy off the line, eases near top */
        float sp = *speed < 0 ? -*speed : *speed;
        float a = PHYS_ACCEL * g_phys_tune.accel * (1.15f - 0.55f*sp/PHYS_MAXSPD)
                  * throttle * sf->accel * vh->accel;
        vel[0] += hf[0]*a; vel[1] += hf[1]*a;
    } else if (throttle < 0) {
        /* moving forward = brakes (strong); at rest / rolling back = reverse */
        float a = PHYS_ACCEL * (fwd > 0.01f ? BRAKE_ACCEL*g_phys_tune.brake*vh->brake
                                            : REVERSE_ACCEL);
        vel[0] += hf[0]*a*throttle; vel[1] += hf[1]*a*throttle;
    } else {
        vel[0] *= COAST_DRAG; vel[1] *= COAST_DRAG;
    }
    vel[0] *= sf->drag; vel[1] *= sf->drag;
    }
    float spd = sqrtf(vel[0]*vel[0]+vel[1]*vel[1]);
    float dir = (vel[0]*hf[0]+vel[1]*hf[1]) < 0 ? -1.f : 1.f;  /* fwd vs reverse */
    if(stage1!=2)*heading += steer * vehicle_yaw(vh,spd) * g_phys_tune.turn * dir * sf->steer * vh->steer;
    /* decompose velocity in the new heading frame, clamp forward, scrub side */
    float nf[2] = { cosf(*heading), sinf(*heading) }, nr[2] = { nf[1], -nf[0] };
    float vf = vel[0]*nf[0]+vel[1]*nf[1], vl = vel[0]*nr[0]+vel[1]*nr[1];
    /* Changing surface must not instantly delete half the car's speed.
       Above its surface limit, lose speed at the normal braking rate. */
    float limit = vf < 0 ? top*REVERSE_SPD_FRAC : top;
    if (!stage1 && fabsf(vf) > limit)
        vf = copysignf(fmaxf(limit,fabsf(vf)-PHYS_ACCEL*BRAKE_ACCEL),vf);
    /* surface and vehicle both scale retention; keep the product a contraction
       so a slide can never be amplified. */
    if(stage1!=2) { float lat = sf->lat * vh->lat;
      if (lat > 0.99f) lat = 0.99f; if (lat < 0.50f) lat = 0.50f;
      vl *= handbrake ? fminf(HANDBRAKE_GRIP,lat+0.07f) : lat; }
    if (handbrake) {
        /* Rear grip releases for a turn, but the brake still dissipates
           momentum. Clamp the loss so stopping cannot become reversing. */
        float speed=hypotf(vf,vl);
        float keep=speed>0 ? fmaxf(0,1-HANDBRAKE_DECEL/speed) : 0;
        vf*=keep;vl*=keep;
    }
    vel[0] = nf[0]*vf + nr[0]*vl; vel[1] = nf[1]*vf + nr[1]*vl;
    *speed = vf;                      /* forward speed, for HUD/collision */
    pos[0] += vel[0]; pos[1] += vel[1];
    return vl < 0 ? -vl : vl;         /* drift magnitude */
}

float phys_car_step(float pos[3],float vel[2],float *heading,float *speed,
                    float throttle,float steer,int handbrake,
                    const PhysSurface *surface,const PhysVehicle *vehicle) {
    return chassis_step(pos,vel,heading,speed,throttle,steer,handbrake,surface,vehicle,0);
}

float phys_stage1_chassis_step(float pos[3],float vel[2],float *heading,float *speed,
                    float steer,int handbrake,const PhysSurface *surface,
                    const PhysVehicle *vehicle) {
    return chassis_step(pos,vel,heading,speed,0,steer,handbrake,surface,vehicle,1);
}

/* Stage4 already integrates yaw and lateral forces; retain only host Space
 * stop/hold and position publication from the existing chassis helper. */
float phys_stage4_chassis_step(float pos[3],float vel[2],float *heading,float *speed,
                    int handbrake,const PhysSurface *surface,const PhysVehicle *vehicle) {
    return chassis_step(pos,vel,heading,speed,0,0,handbrake,surface,vehicle,2);
}

/* Full throttle settles where the tapered thrust equals road drag:
   v = d*A*(1.15 - 0.55*v/MAX) / (1 - d), solved for v, then the tuned cap. */
float phys_vehicle_top_speed(const PhysVehicle *vh) {
    const PhysSurface *sf=&PHYS_SURF_ROAD;
    float a=PHYS_ACCEL*g_phys_tune.accel*sf->accel*(vh && vh->accel>0?vh->accel:1),d=sf->drag;
    float v=1.15f*d*a/(1-d+.55f*d*a/PHYS_MAXSPD);
    return fminf(v,g_phys_tune.top_kmh/3.6f/PHYS_TICKRATE*sf->topfrac);
}

/* Heading turns by the same full-lock yaw as phys_car_step; the radius is
   speed/yaw. Below the turn ramp yaw grows with speed, so the radius has a
   floor (~18 m stock) that no speed can beat. */
float phys_vehicle_corner_speed(const PhysVehicle *vh, float radius) {
    float lock=g_phys_tune.turn*PHYS_SURF_ROAD.steer*(vh && vh->steer>0?vh->steer:1);
    float lo=0,hi=phys_vehicle_top_speed(vh);
    for(int k=0;k<24;k++) {
        float v=.5f*(lo+hi);
        float yaw=lock*vehicle_yaw(vh,v);
        if(v<=yaw*radius)lo=v;else hi=v;
    }
    return lo;
}

float phys_vehicle_brake_decel(const PhysVehicle *vh) {
    return PHYS_ACCEL*BRAKE_ACCEL*g_phys_tune.brake*(vh && vh->brake>0?vh->brake:1);
}

float phys_drive_step(float pos[3], float vel[2], float *heading, float *speed,
                      float throttle, float steer, int handbrake,
                      const PhysSurface *sf, const PhysVehicle *vh,
                      const PhysRideState *ride) {
    if (!ride || ride->contact_mask) {
        PhysSurface surface=sf?*sf:PHYS_SURF_ROAD;
        /* A wall supplies the lateral constraint. Tyres must not continually
           turn tangential momentum back into the blocked heading. Keep some
           scrub so an angled car creeps along the wall under throttle. */
        if(ride && !handbrake &&
           (ride->wall_normal[0]*cosf(*heading)+ride->wall_normal[1]*sinf(*heading))*throttle<0)
            surface.lat=.98f/(vh && vh->lat>0?vh->lat:1);
        return phys_car_step(pos,vel,heading,speed,throttle,steer,handbrake,&surface,vh);
    }
    pos[0]+=vel[0];pos[1]+=vel[1];
    *speed=vel[0]*cosf(*heading)+vel[1]*sinf(*heading);
    return fabsf(vel[0]*sinf(*heading)-vel[1]*cosf(*heading));
}

float phys_ride_wall_contact(PhysRideState *ride,const float before[2],const float after[2]) {
    float dx=after[0]-before[0],dy=after[1]-before[1],removed=hypotf(dx,dy);
    ride->wall_normal[0]=removed>1e-6f?dx/removed:0;
    ride->wall_normal[1]=removed>1e-6f?dy/removed:0;
    return removed*PHYS_TICKRATE;
}

float phys_ride_wall_response(PhysRideState *ride,const float before[2],float after[2]) {
    float impulse=phys_ride_wall_contact(ride,before,after);
    if(!ride->contact_mask && impulse>2.5f) {
        after[0]+=.20f*(after[0]-before[0]);
        after[1]+=.20f*(after[1]-before[1]);
    }
    return impulse;
}

void phys_selftest(void) {
    /* the NFSU2 tuning targets, asserted: 0-100 in 3-6 s, top ~220 km/h,
       100-0 braking well under 5 s */
    float pos[3]={0,0,0}, vel[2]={0,0}, h=0, spd=0;
    int t100 = -1;
    for (int t = 1; t <= 60*60; t++) {
        phys_car_step(pos, vel, &h, &spd, 1.0f, 0, 0, NULL, NULL);
        if (t100 < 0 && PHYS_KMH(spd) >= 100.0f) t100 = t;
    }
    assert(t100 > 2*60 && t100 < 6*60);
    assert(PHYS_KMH(spd) > 200.0f && PHYS_KMH(spd) < 232.0f);
    /* Car-derived limits agree with the stepped model: flat-out speed matches
       the settled run above; a weak car settles lower; tight radii admit no
       speed; wider radii admit more; braking is the thrust-scaled brake. */
    {
        float top=phys_vehicle_top_speed(NULL);
        assert(fabsf(PHYS_KMH(top)-PHYS_KMH(spd))<3);
        PhysVehicle weak={.65f,1,1,1,1,1};
        assert(phys_vehicle_top_speed(&weak)<top*.9f);
        assert(phys_vehicle_corner_speed(NULL,10)==0);
        float r30=phys_vehicle_corner_speed(NULL,30),r100=phys_vehicle_corner_speed(NULL,100);
        assert(r30>0 && r100>r30 && r100<=top);
        assert(fabsf(phys_vehicle_brake_decel(NULL)*PHYS_TICKRATE*PHYS_TICKRATE-10.5f)<.01f);
    }
    /* brake from ~100 km/h */
    vel[0] = cosf(h)*100.0f/3.6f/PHYS_TICKRATE; vel[1] = sinf(h)*100.0f/3.6f/PHYS_TICKRATE;
    int tstop = -1;
    for (int t = 1; t <= 8*60 && tstop < 0; t++) {
        phys_car_step(pos, vel, &h, &spd, -1.0f, 0, 0, NULL, NULL);
        if (spd <= 0.0f) tstop = t;
    }
    assert(tstop > 0 && tstop < 5*60);

    /* Full keyboard lock at 50 km/h must remain an arcade turn, not rotate the
       car through a U-turn and beyond in two seconds. */
    {
        float p[3]={0,0,0}, v[2]={50.0f/3.6f/PHYS_TICKRATE,0}, hd=0, s=0;
        for (int t=0;t<120;t++) phys_car_step(p,v,&hd,&s,1.0f,1.0f,0,NULL,NULL);
        assert(hd > 1.40f && hd < 2.15f);       /* about 80..123 degrees */
    }
    {
        float st=0.0f;
        st=phys_steer_response(st,1.0f);
        assert(st > 0.05f && st < 0.20f);       /* no instant full lock */
        for (int t=1;t<10;t++) st=phys_steer_response(st,1.0f);
        assert(st > 0.70f && st < 0.90f);       /* responsive inside 1/6 s */
        for (int t=0;t<16;t++) st=phys_steer_response(st,0.0f);
        assert(fabsf(st) < 0.05f);              /* recentres promptly */
    }

    /* --- surface profiles (M114) --------------------------------------------
     * Flat ground, sustained full throttle, identical inputs: terrain must
     * settle materially below road speed without excessive sideways drift. */
    {
        float rp[3]={0,0,0}, rv[2]={0,0}, rh=0, rs=0;
        float tp[3]={0,0,0}, tv[2]={0,0}, th=0, ts=0;
        for (int t = 0; t < 60*60; t++) {
            phys_car_step(rp, rv, &rh, &rs, 1.0f, 0, 0, &PHYS_SURF_ROAD, NULL);
            phys_car_step(tp, tv, &th, &ts, 1.0f, 0, 0, &PHYS_SURF_TERRAIN, NULL);
        }
        assert(PHYS_KMH(ts) < 0.65f * PHYS_KMH(rs));   /* materially slower */
        assert(PHYS_KMH(ts) > 5.0f);                   /* still drivable */
        /* Release steering with sideways momentum: recover in half a second,
           while dirt remains slightly less grippy than asphalt. */
        float ap[3]={0},av[2]={.2f,.1f},ah=0,as2=0;
        float bp[3]={0},bv[2]={.2f,.1f},bh=0,bs=0;
        for (int t = 0; t < 30; t++) {
            phys_car_step(ap,av,&ah,&as2,0,0,0,&PHYS_SURF_ROAD,NULL);
            phys_car_step(bp,bv,&bh,&bs,0,0,0,&PHYS_SURF_TERRAIN,NULL);
        }
        assert(bv[1]>av[1] && bv[1]<.004f && bp[1]<.85f);
        /* Asphalt -> dirt decelerates progressively, with no speed snap. */
        bv[0]=200.0f/3.6f/PHYS_TICKRATE;bv[1]=0;
        phys_car_step(bp,bv,&bh,&bs,0,0,0,&PHYS_SURF_TERRAIN,NULL);
        assert(PHYS_KMH(bs)>195 && PHYS_KMH(bs)<200);
    }

    /* Space stops and holds in either direction, still permits a sliding
       turn, and releasing it restores powered acceleration. */
    for(int reverse=0;reverse<2;reverse++) {
        float p[3]={0},v[2]={reverse?-.2f:.2f,0},h=0,s=v[0];
        for(int t=0;t<240;t++) {
            float before=hypotf(v[0],v[1]);
            phys_car_step(p,v,&h,&s,reverse?-1:1,0,1,NULL,NULL);
            assert(hypotf(v[0],v[1])<=before && s*(reverse?-1:1)>=0);
        }
        assert(v[0]==0 && v[1]==0);
        phys_car_step(p,v,&h,&s,1,0,0,NULL,NULL);
        assert(s>0);
    }
    {
        float p[3]={0},v[2]={.3f,0},h=0,s=.3f;
        for(int t=0;t<30;t++)phys_car_step(p,v,&h,&s,0,1,1,NULL,NULL);
        assert(h>.1f && fabsf(-v[0]*sinf(h)+v[1]*cosf(h))>.02f);
        assert(hypotf(v[0],v[1])<.3f);
    }

    /* --- vehicle profiles (M121) ---------------------------------------------
     * Geometry-derived factors must stay inside their clamps for anything the
     * fleet can hand us, including the extremes (10.2 m^3 roadster, 165.8 m^3
     * bus) and degenerate/missing measurements. */
    {
        const float ex[][6] = {
            {  3.9f, 1.9f, 1.2f, 2.43f, 1.43f, 0.188f },   /* smallest measured */
            {  4.8f, 2.5f, 1.8f, 3.11f, 1.76f, 0.284f },   /* HUMMER */
            { 12.0f, 2.6f, 4.5f, 7.88f, 2.63f, 0.489f },   /* largest measured */
            {  0.0f, 0.0f, 0.0f, 0.00f, 0.00f, 0.000f },   /* nothing measured */
        };
        for (int i = 0; i < 4; i++) {
            PhysVehicle v = phys_vehicle_from_geometry(ex[i][0], ex[i][1], ex[i][2],
                                                       ex[i][3], ex[i][4], ex[i][5]);
            assert(v.accel >= 0.75f && v.accel <= 1.25f);
            assert(v.brake >= 0.75f && v.brake <= 1.25f);
            assert(v.steer >= 0.80f && v.steer <= 1.20f);
            assert(v.lat   >= 0.90f && v.lat   <= 1.10f);
            assert(v.pitch_load >= 0.70f && v.pitch_load <= 1.40f);
            assert(v.roll_load  >= 0.70f && v.roll_load  <= 1.40f);
        }
        /* a neutral profile must reproduce the NULL path exactly */
        PhysVehicle nv = { 1, 1, 1, 1, 1, 1 };
        float ap[3]={0,0,0}, av[2]={0,0}, ah=0, as3=0;
        float bp[3]={0,0,0}, bv[2]={0,0}, bh=0, bs2=0;
        for (int t = 0; t < 600; t++) {
            phys_car_step(ap, av, &ah, &as3, 1.0f, 0.5f, 0, NULL, NULL);
            phys_car_step(bp, bv, &bh, &bs2, 1.0f, 0.5f, 0, NULL, &nv);
        }
        assert(ap[0] == bp[0] && ap[1] == bp[1] && ah == bh && as3 == bs2);
        /* braking still stops a heavy car: the slowest brake factor is 0.75 */
        PhysVehicle hv = { .accel=0.75f, .brake=0.75f, .steer=1, .lat=1,
                           .pitch_load=1, .roll_load=1 };
        float cp2[3]={0,0,0}, cv[2], ch=0, cs3=0; int stop = -1;
        cv[0]=100.0f/3.6f/PHYS_TICKRATE; cv[1]=0;
        for (int t = 1; t <= 10*60 && stop < 0; t++) {
            phys_car_step(cp2, cv, &ch, &cs3, -1.0f, 0, 0, NULL, &hv);
            if (cs3 <= 0.0f) stop = t;
        }
        assert(stop > 0 && stop < 7*60);

        /* The primary path must respond to values read from GLOBALB rather
           than silently collapsing back to one shared vehicle profile. */
        N2PhysicsAttr a = { .mass_tonnes=1.25f, .idle_rpm=800,
            .redline_rpm=6500, .limiter_rpm=7000, .steer_ratio=1.05f };
        for(int i=0;i<9;i++)a.torque[i]=.12f+i*.01f;
        for(int level=0;level<4;level++) {
            a.gearbox[level].final_drive=4.0f;
            a.gearbox[level].forward[0]=3.2f;
        }
        for(int i=0;i<9;i++)a.torque_gain[3][i]=.05f;
        PhysVehicle stock=phys_vehicle_from_source(&a,0,0,1.5f,2.7f,1.5f,.22f);
        a.mass_tonnes*=2;
        assert(phys_vehicle_from_source(&a,0,0,1.5f,2.7f,1.5f,.22f).accel<stock.accel);
        a.mass_tonnes*=.5f;a.steer_ratio=1.25f;
        assert(phys_vehicle_from_source(&a,0,0,1.5f,2.7f,1.5f,.22f).steer>stock.steer);
        a.steer_ratio=1.05f;
        assert(phys_vehicle_from_source(&a,3,0,1.5f,2.7f,1.5f,.22f).accel>stock.accel);
        a.mass_tonnes=1.15f; /* stock exceeds the former 1.35 ceiling */
        stock=phys_vehicle_from_source(&a,0,0,1.5f,2.7f,1.5f,.22f);
        assert(stock.accel==1.35f);
        assert(phys_vehicle_from_source(&a,3,0,1.5f,2.7f,1.5f,.22f).accel>stock.accel);
        a.gearbox[2].final_drive=4.4f;
        assert(phys_vehicle_from_source(&a,0,2,1.5f,2.7f,1.5f,.22f).accel>stock.accel);
        assert(fabsf(stock.pitch_load-phys_vehicle_from_geometry(0,0,1.5f,2.7f,1.5f,.22f).pitch_load)<1e-6f);
    }

    /* Hard steering reversals and acceleration/braking must never lift a
       tyre or remove control. Body lean uses a separate render pose. */
    for(int profile=0;profile<3;profile++) {
        PhysRideSupport s = {
            .z={0,0,0,0}, .valid={1,1,1,1},
            .ax={1.25f,1.25f,-1.25f,-1.25f},
            .ay={.75f,-.75f,.75f,-.75f}, .vz={0,0,0,0}
        };
        PhysVehicle v = phys_vehicle_from_geometry(4.4f,1.9f,1.5f,2.7f,1.5f,.22f);
        v.roll_load=.7f+.35f*profile;
        PhysRideState r; phys_ride_init(&r,&s);
        float pos[3]={0},h=0,spd=(60+80*profile)/3.6f/PHYS_TICKRATE;
        float vel[2]={spd,0};
        for(int i=0;i<480;i++) {
            float steer=i<180 ? 0 : i<240 ? 1 : i<300 ? -1 : 0;
            float oldh=h,vx=vel[0],vy=vel[1];
            phys_drive_step(pos,vel,&h,&spd,i<300?1:-1,steer,0,NULL,&v,&r);
            float lateral=(-(vel[0]-vx)*sinf(h)+(vel[1]-vy)*cosf(h))
                          *PHYS_TICKRATE*PHYS_TICKRATE;
            phys_ride_lean(&r,&v,lateral,1.0f/60.0f);
            phys_ride_step(&r,&s,1.0f/60.0f);
            assert(r.contact_mask==15 && r.air_frames==0);
            assert(fabsf(r.z)<1e-6f && fabsf(r.pitch)<1e-6f && fabsf(r.roll)<1e-6f);
            for(int k=0;k<4;k++)assert(fabsf(phys_ride_wheel_z(&r,&s,k))<1e-6f);
            if(steer)assert((h-oldh)*steer>0); /* steering authority survives */
            assert(fabsf(r.body_roll)<=.070001f);
            if(i==239)assert(r.body_roll>.01f);
            if(i==299)assert(r.body_roll<-.01f);
        }
        for(int i=0;i<120;i++)phys_ride_lean(&r,&v,0,1.0f/60.0f);
        assert(fabsf(r.body_roll)<.0001f);
        /* The body leans but the wheel basis does not, at any heading. */
        r.body_roll=.07f;
        for(int i=0;i<8;i++) {
            float wheel[3],body[3];
            phys_ride_up(&r,i*.785398f,wheel);
            phys_ride_body_up(&r,i*.785398f,body);
            assert(wheel[2]==1 && body[2]<.999f);
        }
        r.contact_mask=0;
        for(int i=0;i<120;i++)phys_ride_lean(&r,&v,100,1.0f/60.0f);
        assert(fabsf(r.body_roll)<.0001f); /* relax in genuine flight */
    }

}

/* Clip a convex face against one horizontal half-space. A triangle clipped
 * by the car's two parallel height planes has at most five vertices (eight
 * slots also accommodate duplicate boundary vertices). Crossing endpoints
 * have different Z, so the interpolation denominator cannot be zero. */
/* Contact precision adapted from luigiazoreng/OpenUG2 (MIT), 37aa070. */
static int cw_clip_z(const double in[][3], int count, double out[][3],
                     float z, int keep_above) {
    int n = 0;
    for (int i = 0; i < count; i++) {
        const double *a = in[i], *b = in[(i+1)%count];
        int ai = keep_above ? a[2] >= z : a[2] <= z;
        int bi = keep_above ? b[2] >= z : b[2] <= z;
        if (ai) { memcpy(out[n], a, sizeof out[n]); n++; }
        if (ai != bi) {
            double u = (z - a[2]) / (b[2] - a[2]);
            out[n][0] = a[0] + (b[0] - a[0]) * u;
            out[n][1] = a[1] + (b[1] - a[1]) * u;
            out[n][2] = z;
            n++;
        }
    }
    return n;
}

/* Does this mesh present an actual wall to the car here, and WHICH feature?
 * Near-vertical face, clipped to car height before measuring XY distance.
 * The union span still uses authored faces, so a thin height overlap with a
 * tall wall is not mistaken for a mesh seam. The normal comes from the closest point to
 * the car centre, never from triangle winding, so a wall pushes the car away
 * from itself rather than along whatever axis its bounding box prefers. */
/* Closest points of two XY segments. An intersection must be tested first:
 * endpoint projections alone miss the middle of a long vehicle side. */
static double cw_segment_pair(float ax,float ay,float bx,float by,
        const double *p,const double *q,double *carx,double *cary,double *wallx,double *wally) {
    double ux=(double)bx-ax,uy=(double)by-ay,vx=q[0]-p[0],vy=q[1]-p[1];
    double det=ux*vy-uy*vx;
    if(fabs(det)>1e-9f) {
        double dx=p[0]-ax,dy=p[1]-ay;
        double t=(dx*vy-dy*vx)/det,u=(dx*uy-dy*ux)/det;
        if(t>=0 && t<=1 && u>=0 && u<=1) {
            *carx=*wallx=ax+t*ux;*cary=*wally=ay+t*uy;return 0;
        }
    }
    double best=1e30f;
    for(int i=0;i<4;i++) {
        double x,y,cx,cy,wx,wy;
        if(i<2) {
            cx=i?bx:ax;cy=i?by:ay;
            double l2=vx*vx+vy*vy;
            double t=l2>1e-9f?((cx-p[0])*vx+(cy-p[1])*vy)/l2:0;
            t=t<0?0:t>1?1:t;wx=p[0]+t*vx;wy=p[1]+t*vy;
        } else {
            wx=i==2?p[0]:q[0];wy=i==2?p[1]:q[1];
            double l2=ux*ux+uy*uy;
            double t=l2>1e-9f?((wx-ax)*ux+(wy-ay)*uy)/l2:0;
            t=t<0?0:t>1?1:t;cx=ax+t*ux;cy=ay+t*uy;
        }
        x=cx-wx;y=cy-wy;double d=x*x+y*y;
        if(d<best){best=d;*carx=cx;*cary=cy;*wallx=wx;*wally=wy;}
    }
    return best;
}

float phys_wall_face_height(const float a[3],const float b[3],const float c[3]) {
    const float *p[3]={a,b,c};
    float longest=0,height=0;
    for(int k=0;k<3;k++) {
        const float *u=p[k],*v=p[(k+1)%3],*w=p[(k+2)%3];
        float dx=v[0]-u[0],dy=v[1]-u[1],len=dx*dx+dy*dy;
        if(len<=longest)continue;
        longest=len;
        float t=((w[0]-u[0])*dx+(w[1]-u[1])*dy)/len;
        height=fabsf(w[2]-(u[2]+t*(v[2]-u[2])));
    }
    return height;
}

/* Ground bundles contain combined prop meshes too: a mural/retaining wall
   can be TRN_*_PROPS while sharing the ground renderer's TERRAIN category. */
static int embedded_prop_mesh(const N2Mesh *m) {
    return m->scen==N2_SC_TERRAIN && !strncmp(m->sname,"TRN_",4) &&
           strstr(m->sname,"_PROPS")!=NULL;
}

/* Fixed boundary roles come from each asset's own name; coordinates and car
   identity are never classifiers. A planter uses its base, not its foliage. */
typedef struct { float x,y,z0,z1; int mesh,post,planter; } BoundaryBase;
typedef struct { float x,y; } BoundaryPoint;
static int boundary_point_cmp(const void *a,const void *b) {
    const BoundaryPoint *p=a,*q=b;
    return p->x<q->x?-1:p->x>q->x?1:p->y<q->y?-1:p->y>q->y;
}
static float boundary_cross(BoundaryPoint a,BoundaryPoint b,BoundaryPoint c) {
    return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
}
static int boundary_base_cmp(const void *a,const void *b) {
    const BoundaryBase *p=a,*q=b;
    return p->x<q->x?-1:p->x>q->x?1:p->y<q->y?-1:p->y>q->y?1:p->mesh-q->mesh;
}
static void boundary_quad(N2Mesh *m,float ax,float ay,float az,
                          float bx,float by,float bz) {
    int v=m->wall_nverts,i=m->wall_nidx;
    float height=m->wall_height>0?m->wall_height:2.5f;
    float points[4][3]={{ax,ay,az},{bx,by,bz},{bx,by,bz+height},{ax,ay,az+height}};
    for(int k=0;k<4;k++)memcpy(m->wall_verts+(v+k)*5,points[k],sizeof points[k]);
    const int indices[6]={0,1,2,0,2,3};
    for(int k=0;k<6;k++)m->wall_idx[i+k]=(uint16_t)(v+indices[k]);
    m->wall_nverts+=4;m->wall_nidx+=6;
}

/* Use authored wall traces before falling back to a base hull. A hull of a
   curved/concave hedge closes empty road between its ends. */
static int boundary_wall_edge(const N2Mesh *m,int t,float a[3],float b[3],float ceiling) {
    const float *p[3]={m->verts+5*m->idx[t],m->verts+5*m->idx[t+1],
                      m->verts+5*m->idx[t+2]};
    float ux=p[1][0]-p[0][0],uy=p[1][1]-p[0][1],uz=p[1][2]-p[0][2];
    float vx=p[2][0]-p[0][0],vy=p[2][1]-p[0][1],vz=p[2][2]-p[0][2];
    float nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
    float len=sqrtf(nx*nx+ny*ny+nz*nz);
    /* A reviewed barrier model also traces its tilted rail profile: a W-beam
       is 0.16 m faces at |nz| 0.40-0.64 between posts 3.3 m apart, so the
       vertical/seam filter alone leaves car-wide gaps. Flat tops stay out. */
    int declared=m->wall_height>0;
    if(len<1e-6f || fabsf(nz/len)>=(declared?.70f:.30f) ||
       (!declared && phys_wall_face_height(p[0],p[1],p[2])<WALL_MIN_FACE_SPAN))return 0;
    float longest=0;int edge=0;
    for(int k=0;k<3;k++) {
        float dx=p[k][0]-p[(k+1)%3][0],dy=p[k][1]-p[(k+1)%3][1];
        if(dx*dx+dy*dy>longest){longest=dx*dx+dy*dy;edge=k;}
    }
    memcpy(a,p[edge],3*sizeof *a);memcpy(b,p[(edge+1)%3],3*sizeof *b);
    /* Material slices share vertices: recover the lower endpoint at each XY,
       retaining the source slope instead of levelling the entire boundary. */
    for(int v=0;v<m->nverts;v++) {
        const float *q=m->verts+5*v;
        if(fabsf(q[0]-a[0])<.001f && fabsf(q[1]-a[1])<.001f)a[2]=fminf(a[2],q[2]);
        if(fabsf(q[0]-b[0])<.001f && fabsf(q[1]-b[1])<.001f)b[2]=fminf(b[2],q[2]);
    }
    return a[2]<=ceiling && b[2]<=ceiling;
}

int phys_prepare_boundaries(N2Scene *s) {
    BoundaryBase *bases=malloc((size_t)s->count*sizeof *bases);
    int *next=malloc((size_t)s->count*sizeof *next);
    if(s->count && (!bases || !next)){free(bases);free(next);return 0;}
    for(int i=0;i<s->count;i++)next[i]=-1;
    int n=0;
    for(int i=0;i<s->count;i++) {
        N2Mesh *m=&s->meshes[i];
        free(m->wall_verts);free(m->wall_idx);
        m->wall_verts=NULL;m->wall_idx=NULL;m->wall_nverts=m->wall_nidx=0;
        if(m->wall_policy==1 || (m->wall_policy==2 && m->wall_height==0))continue;
        int post=strstr(m->sname,"PATHGUARD")!=NULL;
        int planter=((strstr(m->sname,"PLANTER") || strstr(m->sname,"HEDGE") ||
                      strstr(m->sname,"FLOWERS")) && !strstr(m->sname,"OVERHANG")) ||
            !strncmp(m->sname,"TRN_MEDIAN",10) || strstr(m->sname,"GREENBARRIER") ||
            strstr(m->sname,"HEDGEWALL") || strstr(m->sname,"BUSHBOTTOMWALL");
        if((!post && !planter && m->wall_height<=0) || m->nverts<3)continue;
        float x0=INFINITY,y0=INFINITY,z0=INFINITY,x1=-INFINITY,y1=-INFINITY,z1=-INFINITY;
        for(int v=0;v<m->nverts;v++) {
            float *p=m->verts+v*5;
            x0=fminf(x0,p[0]);x1=fmaxf(x1,p[0]);
            y0=fminf(y0,p[1]);y1=fmaxf(y1,p[1]);
            z0=fminf(z0,p[2]);z1=fmaxf(z1,p[2]);
        }
        if(!isfinite(x0+y0+z0+x1+y1+z1))continue;
        bases[n++]=(BoundaryBase){(x0+x1)*.5f,(y0+y1)*.5f,z0,z1,i,post,planter};
    }
    qsort(bases,n,sizeof *bases,boundary_base_cmp);
    /* Material slices share a whole object's vertices. Keep one boundary per
       occurrence even when the parser emitted several draw meshes for it. */
    int unique=0;
    for(int i=0;i<n;i++) {
        int duplicate=0;
        for(int j=unique-1;j>=0 && bases[j].x>=bases[i].x-.001f;j--) {
            if(fabsf(bases[j].y-bases[i].y)<.001f &&
               fabsf(bases[j].z0-bases[i].z0)<.001f &&
               !strcmp(s->meshes[bases[j].mesh].sname,s->meshes[bases[i].mesh].sname) &&
               (!s->meshes[bases[j].mesh].placement_id || !s->meshes[bases[i].mesh].placement_id ||
                s->meshes[bases[j].mesh].placement_id==s->meshes[bases[i].mesh].placement_id)) {
                int owner=bases[j].mesh,slice=bases[i].mesh;
                next[slice]=next[owner];next[owner]=slice;
                duplicate=1;break;
            }
        }
        if(!duplicate)bases[unique++]=bases[i];
    }
    for(int i=0;i<unique;i++) {
        BoundaryBase *b=&bases[i];N2Mesh *m=&s->meshes[b->mesh];
        int faces=0;float a[3],q[3];
        /* Foliage is above the planter's base; material slices own different faces. */
        float ceiling=b->planter && (m->scen==N2_SC_TREE || m->scen==N2_SC_PROP)?b->z0+.60f:INFINITY;
        if(!b->post)for(int mi=b->mesh;mi>=0;mi=next[mi]) {
            N2Mesh *slice=&s->meshes[mi];
            for(int t=0;t+2<slice->nidx;t+=3)faces+=boundary_wall_edge(slice,t,a,q,ceiling);
        }
        if(faces>16000)continue; /* Keep source faces if a 16-bit proxy cannot fit. */
        if(faces>0) {
            m->wall_verts=calloc((size_t)faces*4*5,sizeof *m->wall_verts);
            m->wall_idx=malloc((size_t)faces*6*sizeof *m->wall_idx);
            if(!m->wall_verts || !m->wall_idx){free(bases);free(next);return 0;}
            for(int mi=b->mesh;mi>=0;mi=next[mi]) {
                N2Mesh *slice=&s->meshes[mi];
                for(int t=0;t+2<slice->nidx;t+=3)if(boundary_wall_edge(slice,t,a,q,ceiling))
                    boundary_quad(m,a[0],a[1],a[2],q[0],q[1],q[2]);
            }
            continue;
        }
        BoundaryPoint *p=malloc((size_t)m->nverts*sizeof *p);
        BoundaryPoint *h=malloc((size_t)(2*m->nverts+1)*sizeof *h);
        if(!p || !h){free(p);free(h);free(bases);free(next);return 0;}
        int np=0,nh=0;
        for(int v=0;v<m->nverts;v++)if(m->verts[v*5+2]<=b->z0+.60f)
            p[np++]=(BoundaryPoint){m->verts[v*5],m->verts[v*5+1]};
        qsort(p,np,sizeof *p,boundary_point_cmp);
        for(int k=0;k<np;k++) {
            while(nh>=2 && boundary_cross(h[nh-2],h[nh-1],p[k])<=0)nh--;
            h[nh++]=p[k];
        }
        int lower=nh;
        for(int k=np-2;k>=0;k--) {
            while(nh>lower && boundary_cross(h[nh-2],h[nh-1],p[k])<=0)nh--;
            h[nh++]=p[k];
        }
        if(nh>1)nh--;
        free(p);
        if(nh<(m->wall_height>0?2:3) || nh>16000){free(h);continue;}
        /* Two row neighbours at most; short links do not close road openings.
           The X-sorted sweep bounds neighbour work to a local strip. */
        int near[2]={-1,-1};float dmin[2]={3.5f*3.5f,3.5f*3.5f};
        if(b->post)for(int pass=0;pass<2;pass++) {
            for(int j=0;j<unique;j++) {
                BoundaryBase *q=&bases[j];
                if(q->x<b->x-3.5f)continue;if(q->x>b->x+3.5f)break;
                if(j==i || !q->post || fabsf(q->z0-b->z0)>.75f ||
                   strcmp(m->sname,s->meshes[q->mesh].sname))continue;
                float dx=q->x-b->x,dy=q->y-b->y,dd=dx*dx+dy*dy;
                if(dd<.04f || dd>=dmin[pass])continue;
                if(pass && near[0]>=0) {
                    BoundaryBase *a=&bases[near[0]];
                    if(dx*(a->x-b->x)+dy*(a->y-b->y)>-.25f*sqrtf(dd*dmin[0]))continue;
                }
                near[pass]=j;dmin[pass]=dd;
            }
            if(near[0]<0)break;
        }
        m->wall_verts=calloc((size_t)(nh+2)*4*5,sizeof *m->wall_verts);
        m->wall_idx=malloc((size_t)(nh+2)*6*sizeof *m->wall_idx);
        if(!m->wall_verts || !m->wall_idx){free(h);free(bases);free(next);return 0;}
        for(int k=0;k<nh;k++) {
            BoundaryPoint a=h[k],q=h[(k+1)%nh];
            boundary_quad(m,a.x,a.y,b->z0,q.x,q.y,b->z0);
        }
        for(int k=0;k<2;k++)if(near[k]>=0) {
            BoundaryBase *q=&bases[near[k]];
            boundary_quad(m,b->x,b->y,b->z0,q->x,q->y,q->z0);
        }
        free(h);
    }
    free(bases);free(next);return 1;
}

static int wall_face_geometry(const float *A,const float *B,const float *C,
        float face_min,float face_max,float n[3],float *zlo,float *zhi) {
    float e1[3],e2[3];
    for(int a=0;a<3;a++){e1[a]=B[a]-A[a];e2[a]=C[a]-A[a];}
    n[0]=e1[1]*e2[2]-e1[2]*e2[1];n[1]=e1[2]*e2[0]-e1[0]*e2[2];n[2]=e1[0]*e2[1]-e1[1]*e2[0];
    float L=sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    if(L<1e-9f || fabsf(n[2]/L)>=.30f)return 0;
    *zlo=fminf(A[2],fminf(B[2],C[2]));*zhi=fmaxf(A[2],fmaxf(B[2],C[2]));
    if(*zhi-*zlo<face_min || *zhi-*zlo>face_max)return 0;
    return face_min<=0 || phys_wall_face_height(A,B,C)>=face_min;
}

int phys_wall_debug_face(const N2Mesh *m,int triangle,float face_min,float out[9]) {
    if(!m || !out || triangle<0 || m->prop_broken || n2_world_effect_only(m) || n2_world_body_disabled(m))return 0;
    const float *verts=m->wall_verts?m->wall_verts:m->verts;
    const uint16_t *idx=m->wall_verts?m->wall_idx:m->idx;
    int nidx=m->wall_verts?m->wall_nidx:m->nidx,nv=m->wall_verts?m->wall_nverts:m->nverts;
    if(!verts || !idx || triangle>=nidx/3)return 0;
    idx+=triangle*3;
    if(idx[0]>=nv || idx[1]>=nv || idx[2]>=nv)return 0;
    if(embedded_prop_mesh(m))face_min=fmaxf(face_min,WALL_MIN_FACE_SPAN);
    const float *a=verts+idx[0]*5,*b=verts+idx[1]*5,*c=verts+idx[2]*5;
    float normal[3],lo,hi;
    if(!wall_face_geometry(a,b,c,face_min,INFINITY,normal,&lo,&hi))return 0;
    memcpy(out,a,3*sizeof(float));memcpy(out+3,b,3*sizeof(float));memcpy(out+6,c,3*sizeof(float));
    return 1;
}

static int cw_shape_feature(const N2Scene *s, int mi, float px, float py,
                    float qx, float qy, float r, float cz0, float cz1,
                    float face_min,float face_max,PhysWallContact *out) {
    if (mi < 0 || mi >= s->count) return 0;
    const N2Mesh *m = &s->meshes[mi];
    if(m->prop_broken || n2_world_effect_only(m) || n2_world_body_disabled(m))return 0;
    const float *verts=m->wall_verts?m->wall_verts:m->verts;
    const uint16_t *idx=m->wall_verts?m->wall_idx:m->idx;
    int nidx=m->wall_verts?m->wall_nidx:m->nidx;
    /* These meshes can contain curbs as well as walls. Reject thin faces by
       thickness rather than by their elevation change along a slope. */
    if(embedded_prop_mesh(m))face_min=fmaxf(face_min,WALL_MIN_FACE_SPAN);
    float r2 = r*r;
    /* Rounding closest points at city coordinates tilts the contact normal. */
    double bestd2 = 1e30f, bcx = 0, bcy = 0, bodyx=px, bodyy=py; int btri = -1;
    float ulo = 1e30f, uhi = -1e30f;                 /* union span of contacts */
    float fnx = 0, fny = 0;                          /* winding normal, fallback */
    /* Exact early-out: only an edge within r of segment p..q contributes, and
       Z clipping keeps edges inside the triangle's XY bounds. */
    float lx0=fminf(px,qx)-r-0.01f, lx1=fmaxf(px,qx)+r+0.01f;
    float ly0=fminf(py,qy)-r-0.01f, ly1=fmaxf(py,qy)+r+0.01f;
    /* A replacement wall is extruded above its model. Burial is judged
       against the model itself, so a deck over a lower road's rail is not
       blocked by that rail's extrusion. Computed only on first contact. */
    float model_top=NAN;
    for (int t = 0; t + 2 < nidx; t += 3) {
        const float *A = verts + idx[t]*5;
        const float *B = verts + idx[t+1]*5;
        const float *C = verts + idx[t+2]*5;
        if ((A[0]<lx0&&B[0]<lx0&&C[0]<lx0) || (A[0]>lx1&&B[0]>lx1&&C[0]>lx1) ||
            (A[1]<ly0&&B[1]<ly0&&C[1]<ly0) || (A[1]>ly1&&B[1]>ly1&&C[1]>ly1)) continue;
        float n[3],zlo,zhi;
        if(!wall_face_geometry(A,B,C,face_min,face_max,n,&zlo,&zhi))continue;
        if (zhi < cz0 || zlo > cz1) continue;                 /* not at car height */
        double points[3][3]={{A[0],A[1],A[2]},{B[0],B[1],B[2]},{C[0],C[1],C[2]}};
        const double *P[8] = { points[0], points[1], points[2] };
        int np = 3;
        double clipped[8][3], work[8][3];
        if (zlo < cz0 || zhi > cz1) {
            memcpy(clipped[0], points[0], sizeof clipped[0]);
            memcpy(clipped[1], points[1], sizeof clipped[1]);
            memcpy(clipped[2], points[2], sizeof clipped[2]);
            np = cw_clip_z(clipped, 3, work, cz0, 1);
            np = cw_clip_z(work, np, clipped, cz1, 0);
            for (int j = 0; j < np; j++) P[j] = clipped[j];
        }
        int touched = 0;
        for (int e = 0; e < np; e++) {
            const double *p0 = P[e], *p1 = P[(e+1)%np];
            double dx = p1[0]-p0[0], dy = p1[1]-p0[1], l2 = dx*dx+dy*dy;
            double u = l2 > 1e-9f ? ((px-p0[0])*dx + (py-p0[1])*dy) / l2 : 0.0f;
            if (u < 0) u = 0; if (u > 1) u = 1;
            double sx = p0[0]+dx*u, sy = p0[1]+dy*u;
            double ox = px - sx, oy = py - sy, d2 = ox*ox + oy*oy;
            double hx=px,hy=py;
            if(px!=qx || py!=qy)
                d2=cw_segment_pair(px,py,qx,qy,p0,p1,&hx,&hy,&sx,&sy);
            if (d2 > r2) continue;
            if(g_phys_wall_buried_hook && isnan(model_top)) {
                model_top=INFINITY;
                if(m->wall_verts && m->wall_height>0) {
                    model_top=-INFINITY;
                    for(int v=0;v<m->nverts;v++)model_top=fmaxf(model_top,m->verts[v*5+2]);
                }
            }
            if(g_phys_wall_buried_hook && g_phys_wall_buried_hook(s,
                (px+qx)*.5f,(py+qy)*.5f,cz0,sx,sy,fminf(zhi,model_top)))continue;
            touched = 1;
            /* closest feature wins; ties go to the lower triangle index, so the
               choice is the same on every run regardless of float noise */
            if (d2 < bestd2 || (d2 == bestd2 && btri >= 0 && t/3 < btri)) {
                bestd2 = d2; bcx = sx; bcy = sy; bodyx=hx;bodyy=hy;btri = t/3;
                float nl = sqrtf(n[0]*n[0]+n[1]*n[1]);
                if (nl > 1e-9f) { fnx = n[0]/nl; fny = n[1]/nl; }
            }
        }
        if (touched) { if (zlo < ulo) ulo = zlo; if (zhi > uhi) uhi = zhi; }
    }
    if (btri < 0) return 0;
    float span = uhi - ulo;
    if (span < WALL_MIN_FACE_SPAN) return 0;     /* a seam, not a barrier */
    if (out) {
        double distance=sqrt(bestd2);
        out->mesh = mi; out->tri = btri; out->cx = bcx; out->cy = bcy;
        out->dist = (float)distance; out->pen = r - out->dist; out->span = span;
        double ox = bodyx - bcx, oy = bodyy - bcy;
        if (out->dist > 1e-6f) {
            out->nx = (float)(ox / distance); out->ny = (float)(oy / distance);
        }
        else {
            /* A segment can straddle a face. Choose the side of its midpoint
             * and clear the whole segment, not just the intersection point. */
            if((px!=qx || py!=qy) && ((px+qx)*.5f-bcx)*fnx+((py+qy)*.5f-bcy)*fny<0)
                {fnx=-fnx;fny=-fny;}
            out->nx=fnx;out->ny=fny;
            if(px!=qx || py!=qy)
                out->pen=r-fminf((px-bcx)*fnx+(py-bcy)*fny,
                                 (qx-bcx)*fnx+(qy-bcy)*fny);
        }
    }
    return 1;
}

int cw_mesh_feature(const N2Scene *s,int mi,float px,float py,
                    float r,float z0,float z1,PhysWallContact *out) {
    return cw_shape_feature(s,mi,px,py,px,py,r,z0,z1,0,INFINITY,out);
}

int cw_probe_contact(const N2Scene *s, int mi, float px, float py,
                     float r, float cz0, float cz1) {
    return cw_mesh_feature(s, mi, px, py, r, cz0, cz1, NULL);
}

static int cw_body_shape(float heading,const float bb[6],float *r,
                         float *ax,float *ay,float *bx,float *by) {
    *r=1.3f;*ax=*ay=*bx=*by=0;
    if(!bb || !isfinite(bb[0]) || !isfinite(bb[1]) || !isfinite(bb[3]) ||
       !isfinite(bb[4]) || bb[3]<=bb[0] || bb[4]<=bb[1])return 0;
    *r=(bb[4]-bb[1])*.5f;
    float mid=(bb[0]+bb[3])*.5f,side=(bb[1]+bb[4])*.5f;
    float rear=fminf(bb[0]+*r,mid),front=fmaxf(bb[3]-*r,mid);
    float c=cosf(heading),s=sinf(heading);
    *ax=c*rear-s*side;*ay=s*rear+c*side;
    *bx=c*front-s*side;*by=s*front+c*side;
    return 1;
}

/* Resolution order is the obstacle order phys_collect_walls produced (mesh
   index order, stable across runs). Each contact is resolved against the
   position the previous one left behind, so overlapping walls compose instead
   of fighting; within one mesh the closest feature wins. */
/* One rect of the resolve pass: returns 1 when it resolved a contact. */
static int cw_resolve_one(int o, float *pos, float *vel, const float obst[][4],
                  const float obz[][2], float r, float cz0, float cz1,
                  const N2Scene *scene, const int *src,
                  PhysWallContact *log, int maxlog, const int *hits,
                  float ax,float ay,float bx,float by,int preview) {
        if(preview && scene && src && src[o]>=0 && src[o]<scene->count &&
           scene->meshes[src[o]].prop_id)return 0;
        float x0=obst[o][0]-r, y0=obst[o][1]-r, x1=obst[o][2]+r, y1=obst[o][3]+r;
        if (pos[0]+fmaxf(ax,bx)<=x0 || pos[0]+fminf(ax,bx)>=x1 ||
            pos[1]+fmaxf(ay,by)<=y0 || pos[1]+fminf(ay,by)>=y1) return 0;
        /* vertical volumes must actually overlap for this to be a collision */
        if (obz && (obz[o][1] < cz0 || obz[o][0] > cz1)) return 0;
        if (scene && src) {
            /* the rect was broad phase only: resolve against the FACE */
            PhysWallContact c;
            if (!cw_shape_feature(scene, src[o], pos[0]+ax, pos[1]+ay,
                                  pos[0]+bx,pos[1]+by,r,cz0,cz1,0,INFINITY,&c))
                return 0;
            float vn = vel[0]*c.nx + vel[1]*c.ny;
            if(!preview && scene->meshes[src[o]].prop_id && g_phys_prop_impact_hook) {
                float incoming[]={vel[0]*PHYS_TICKRATE,vel[1]*PHYS_TICKRATE};
                int impact=g_phys_prop_impact_hook(scene,src[o],incoming,c.nx,c.ny);
                if(impact==2)return 0; /* resident reload of an already fallen panel */
                if(impact) {
                    vel[0]*=.9f;vel[1]*=.9f;
                    if(log && *hits<maxlog)log[*hits]=c;
                    return 1;
                }
            }
            if (c.pen <= 1e-4f && vn >= -1e-6f) return 0; /* sub-mm rounding at world scale:
                                                            a car resting against a
                                                            face is not a response */
            if (c.pen > 0.0f) { pos[0] += c.nx * c.pen; pos[1] += c.ny * c.pen; }
            if (vn < 0) { vel[0] -= vn*c.nx; vel[1] -= vn*c.ny; }  /* keep tangent */
            if (log && *hits < maxlog) log[*hits] = c;
            return 1;
        }
        /* legacy AABB-only path, for callers with no scene to resolve against */
        float pl=pos[0]-x0, pr=x1-pos[0], pd=pos[1]-y0, pu=y1-pos[1], m=pl; int side=0;
        if (pr<m){m=pr;side=1;} if (pd<m){m=pd;side=2;} if (pu<m){m=pu;side=3;}
        if      (side==0){ pos[0]=x0; if(vel[0]>0)vel[0]=0; }
        else if (side==1){ pos[0]=x1; if(vel[0]<0)vel[0]=0; }
        else if (side==2){ pos[1]=y0; if(vel[1]>0)vel[1]=0; }
        else             { pos[1]=y1; if(vel[1]<0)vel[1]=0; }
        return 1;
}

/* Optional exact broad phase for cw_resolve (see physics.h). Rects are binned
   by raw extent; a query collects every rect near the body's start box, plus a
   margin, and visits them in ascending index. Rects outside that set cannot
   overlap until the body has been pushed by the margin; if that ever happens
   the pass finishes with the linear scan from the current index. */
#define CWI_CELL 32.0f
#define CWI_MARGIN 4.0f
static struct {
    const float (*obst)[4]; const float (*obz)[2]; int n;
    float x0, y0; int gw, gh;
    int *start, *list, *big, nbig;   /* big: rects spanning too many cells */
    unsigned *stamp, tick;
    int *cand, ncap;
} g_cwi;

void phys_wall_index_build(const float (*obst)[4], const float (*obz)[2], int nobst) {
    free(g_cwi.start); free(g_cwi.list); free(g_cwi.big); free(g_cwi.stamp); free(g_cwi.cand);
    memset(&g_cwi, 0, sizeof g_cwi);
    if (!obst || nobst <= 0) return;
    float x0=1e30f,y0=1e30f,x1=-1e30f,y1=-1e30f;
    for (int o=0;o<nobst;o++) {
        if(!(obst[o][0]<=obst[o][2] && obst[o][1]<=obst[o][3]))return; /* odd rect: stay linear */
        x0=fminf(x0,obst[o][0]);y0=fminf(y0,obst[o][1]);
        x1=fmaxf(x1,obst[o][2]);y1=fmaxf(y1,obst[o][3]);
    }
    int gw=1+(int)((x1-x0)/CWI_CELL), gh=1+(int)((y1-y0)/CWI_CELL);
    if (gw<=0 || gh<=0 || (long)gw*gh > (1L<<22)) return;
    int *count=calloc((size_t)gw*gh+1,sizeof *count), *big=malloc((size_t)nobst*sizeof *big);
    unsigned *stamp=calloc((size_t)nobst,sizeof *stamp);
    int *cand=malloc((size_t)nobst*sizeof *cand);
    if (!count||!big||!stamp||!cand) {free(count);free(big);free(stamp);free(cand);return;}
    long total=0; int nbig=0;
    #define CWI_SPAN(o,cx0,cy0,cx1,cy1) int cx0=(int)((obst[o][0]-x0)/CWI_CELL), \
        cy0=(int)((obst[o][1]-y0)/CWI_CELL), cx1=(int)((obst[o][2]-x0)/CWI_CELL), \
        cy1=(int)((obst[o][3]-y0)/CWI_CELL)
    for (int o=0;o<nobst;o++) {
        CWI_SPAN(o,cx0,cy0,cx1,cy1);
        if ((long)(cx1-cx0+1)*(cy1-cy0+1) > 64) { big[nbig++]=o; continue; }
        for(int y=cy0;y<=cy1;y++)for(int x=cx0;x<=cx1;x++){count[y*gw+x+1]++;total++;}
    }
    for (int c=0;c<gw*gh;c++) count[c+1]+=count[c];
    int *list=malloc((size_t)(total?total:1)*sizeof *list), *fill=malloc((size_t)gw*gh*sizeof *fill);
    if (!list||!fill) {free(count);free(big);free(stamp);free(cand);free(list);free(fill);return;}
    memcpy(fill,count,(size_t)gw*gh*sizeof *fill);
    for (int o=0;o<nobst;o++) {
        CWI_SPAN(o,cx0,cy0,cx1,cy1);
        if ((long)(cx1-cx0+1)*(cy1-cy0+1) > 64) continue;
        for(int y=cy0;y<=cy1;y++)for(int x=cx0;x<=cx1;x++)list[fill[y*gw+x]++]=o;
    }
    #undef CWI_SPAN
    free(fill);
    g_cwi.obst=obst;g_cwi.obz=obz;g_cwi.n=nobst;g_cwi.x0=x0;g_cwi.y0=y0;g_cwi.gw=gw;g_cwi.gh=gh;
    g_cwi.start=count;g_cwi.list=list;g_cwi.big=big;g_cwi.nbig=nbig;
    g_cwi.stamp=stamp;g_cwi.cand=cand;g_cwi.ncap=nobst;
}

static int cwi_int_cmp(const void *a,const void *b){int x=*(const int*)a,y=*(const int*)b;return (x>y)-(x<y);}

static int cw_resolve(float *pos, float *vel, const float obst[][4],
                  const float obz[][2], int nobst, float r, float cz0, float cz1,
                  const N2Scene *scene, const int *src,
                  PhysWallContact *log, int maxlog,
                  float ax,float ay,float bx,float by,int preview) {
    int hits = 0, from = 0;
    if (g_cwi.start && (const float (*)[4])obst == g_cwi.obst &&
        (const float (*)[2])obz == g_cwi.obz && nobst == g_cwi.n) {
        float m = r + CWI_MARGIN, sx = pos[0], sy = pos[1];
        float qx0=pos[0]+fminf(ax,bx)-m, qx1=pos[0]+fmaxf(ax,bx)+m;
        float qy0=pos[1]+fminf(ay,by)-m, qy1=pos[1]+fmaxf(ay,by)+m;
        int cx0=(int)floorf((qx0-g_cwi.x0)/CWI_CELL), cx1=(int)floorf((qx1-g_cwi.x0)/CWI_CELL);
        int cy0=(int)floorf((qy0-g_cwi.y0)/CWI_CELL), cy1=(int)floorf((qy1-g_cwi.y0)/CWI_CELL);
        if(cx0<0)cx0=0; if(cy0<0)cy0=0; if(cx1>=g_cwi.gw)cx1=g_cwi.gw-1; if(cy1>=g_cwi.gh)cy1=g_cwi.gh-1;
        if (++g_cwi.tick == 0) { memset(g_cwi.stamp,0,(size_t)g_cwi.ncap*sizeof *g_cwi.stamp); g_cwi.tick=1; }
        int nc = 0;
        for (int k=0;k<g_cwi.nbig;k++) { g_cwi.stamp[g_cwi.big[k]]=g_cwi.tick; g_cwi.cand[nc++]=g_cwi.big[k]; }
        for (int y=cy0;y<=cy1;y++) for (int x=cx0;x<=cx1;x++) {
            int c=y*g_cwi.gw+x;
            for (int k=g_cwi.start[c];k<g_cwi.start[c+1];k++) {
                int o=g_cwi.list[k];
                if (g_cwi.stamp[o]!=g_cwi.tick) { g_cwi.stamp[o]=g_cwi.tick; g_cwi.cand[nc++]=o; }
            }
        }
        qsort(g_cwi.cand,(size_t)nc,sizeof *g_cwi.cand,cwi_int_cmp);
        from = nobst;                        /* no linear tail unless pushed far */
        for (int k=0;k<nc;k++) {
            int o=g_cwi.cand[k];
            if (!cw_resolve_one(o,pos,vel,obst,obz,r,cz0,cz1,scene,src,log,maxlog,&hits,ax,ay,bx,by,preview))
                continue;
            hits++;
            if (fabsf(pos[0]-sx) >= CWI_MARGIN || fabsf(pos[1]-sy) >= CWI_MARGIN) { from=o+1; break; }
        }
    }
    for (int o = from; o < nobst; o++)
        if (cw_resolve_one(o,pos,vel,obst,obz,r,cz0,cz1,scene,src,log,maxlog,&hits,ax,ay,bx,by,preview))
            hits++;
    return hits;
}

int collide_walls(float *pos,float *vel,const float obst[][4],
        const float obz[][2],int nobst,float r,float z0,float z1,
        const N2Scene *scene,const int *src,PhysWallContact *log,int maxlog) {
    return cw_resolve(pos,vel,obst,obz,nobst,r,z0,z1,scene,src,log,maxlog,0,0,0,0,0);
}

int collide_body_walls(float *pos,float *vel,float heading,const float bb[6],
        const float obst[][4],const float obz[][2],int nobst,float z0,float z1,
        const N2Scene *scene,const int *src,PhysWallContact *log,int maxlog) {
    float r,ax,ay,bx,by;
    if(!scene || !src || !cw_body_shape(heading,bb,&r,&ax,&ay,&bx,&by))
        return collide_walls(pos,vel,obst,obz,nobst,1.3f,z0,z1,scene,src,log,maxlog);
    return cw_resolve(pos,vel,obst,obz,nobst,r,z0,z1,scene,src,log,maxlog,ax,ay,bx,by,0);
}

int collide_body_walls_preview(float *pos,float *vel,float heading,const float bb[6],
        const float obst[][4],const float obz[][2],int nobst,float z0,float z1,
        const N2Scene *scene,const int *src) {
    float r,ax,ay,bx,by;
    if(!scene || !src || !cw_body_shape(heading,bb,&r,&ax,&ay,&bx,&by))
        return cw_resolve(pos,vel,obst,obz,nobst,1.3f,z0,z1,scene,src,NULL,0,0,0,0,0,1);
    return cw_resolve(pos,vel,obst,obz,nobst,r,z0,z1,scene,src,NULL,0,ax,ay,bx,by,1);
}

int collide_body_mesh_wall(float *pos,float *vel,float heading,const float bb[6],
        float z0,float z1,const N2Scene *scene,int mesh,float face_min,
        float face_max,PhysWallContact *contact) {
    float r,ax,ay,bx,by;cw_body_shape(heading,bb,&r,&ax,&ay,&bx,&by);
    PhysWallContact hit;
    if(!cw_shape_feature(scene,mesh,pos[0]+ax,pos[1]+ay,pos[0]+bx,pos[1]+by,
                         r,z0,z1,face_min,face_max,&hit)) return 0;
    float vn=vel[0]*hit.nx+vel[1]*hit.ny;
    if(hit.pen<=1e-4f && vn>=-1e-6f) return 0;
    if(hit.pen>0){pos[0]+=hit.nx*hit.pen;pos[1]+=hit.ny*hit.pen;}
    if(vn<0){vel[0]-=vn*hit.nx;vel[1]-=vn*hit.ny;}
    if(contact)*contact=hit;
    return 1;
}
void collide_walls_selftest(void) {
    float obst[1][4] = {{0,0,10,10}};
    float p[3]={5,5,0}, v[2]={1,1};
    assert(collide_walls(p, v, obst, NULL, 1, 1.0f, 0, 0, NULL, NULL, NULL, 0) == 1); /* deep inside -> resolved */
    assert(p[0]<=0 || p[0]>=10 || p[1]<=0 || p[1]>=10);    /* ...and now outside the box */
    float p2[3]={0.5f,5,0}, v2[2]={2,0};                   /* near left face, moving +x */
    collide_walls(p2, v2, obst, NULL, 1, 1.0f, 0, 0, NULL, NULL, NULL, 0);
    assert(p2[0] <= -1.0f + 1e-4f && v2[0] == 0.0f);       /* pushed left, +x vel killed */
    float p3[3]={100,100,0}, v3[2]={1,0};
    assert(collide_walls(p3, v3, obst, NULL, 1, 1.0f, 0, 0, NULL, NULL, NULL, 0) == 0); /* far outside */

    /* --- Z overlap gate (M95) --- */
    float obz[1][2] = {{204.4f, 210.5f}};                  /* the M94 slab */
    float q[3]={5,5,199.08f}, qv[2]={1,1};                 /* car 5.3 m BELOW it */
    assert(collide_walls(q, qv, obst, obz, 1, 1.0f, 199.08f, 200.55f, NULL, NULL, NULL, 0) == 0);
    assert(q[0]==5.0f && q[1]==5.0f && qv[0]==1.0f && qv[1]==1.0f);  /* untouched */
    float u[3]={5,5,215.0f}, uv[2]={1,1};                  /* car ABOVE it */
    assert(collide_walls(u, uv, obst, obz, 1, 1.0f, 215.0f, 216.5f, NULL, NULL, NULL, 0) == 0);
    /* XY + Z overlap still resolves exactly as the XY-only path does */
    float w1[3]={5,5,206.0f}, wv1[2]={1,1};
    float w2[3]={5,5,206.0f}, wv2[2]={1,1};
    int h1 = collide_walls(w1, wv1, obst, obz, 1, 1.0f, 206.0f, 207.5f, NULL, NULL, NULL, 0);
    int h2 = collide_walls(w2, wv2, obst, NULL, 1, 1.0f, 0, 0, NULL, NULL, NULL, 0);
    assert(h1 == 1 && h1 == h2);
    assert(w1[0]==w2[0] && w1[1]==w2[1] && wv1[0]==wv2[0] && wv1[1]==wv2[1]);
    /* touching spans count as overlapping (no gap) */
    float t1[3]={5,5,204.4f}, tv1[2]={1,1};
    assert(collide_walls(t1, tv1, obst, obz, 1, 1.0f, 202.9f, 204.4f, NULL, NULL, NULL, 0) == 1);
}

#define WALL_MIN_HEIGHT 2.5f    /* heuristic mesh below this = flat, not a wall */
#define WALL_MAX_SPAN   300.0f  /* skip oversized shells (sky domes etc.) */

/* Which scenery stops a car (Phase 65). Each mesh now carries its asset-name
 * class, so the decision is semantic instead of a pure height guess:
 *   BUILDING / WALL / STRUCT -> solid, except narrow XS roadside signs
 *   TERRAIN                  -> ground, except combined TRN_*_PROPS geometry
 *   PROP  -> MEASURED, not assumed: the XO_ prefix mixes 1x1x1.5 m boxes
 *            (XO_IP_WBOX) with 24x29x36 m office blocks (XO_INDUSTRIALOFFICESA)
 *            and 7x8x26 m tower containers, so the prefix alone cannot decide.
 *            Height bands over L4RA's 939 props: <2 m 254, 2-4 274, 4-8 353,
 *            8-16 359, 16-32 166, >32 60. Street furniture is distinguished by a
 *            SMALL FOOTPRINT (poles/cans/boxes are thin), not by being short --
 *            a streetlight's arm can widen its full box while its base stays
 *            narrow. So a prop is solid when its car-height footprint reaches
 *            PROP_SOLID_SPAN; thinner props
 *            stay out of the AABB set for a future knock-down/rebound pass.
 * Unnamed meshes keep the old N2_OTHER height heuristic. */
#define PROP_SOLID_SPAN 3.0f
static int scen_is_wall(int sc) {
    return sc == N2_SC_BUILDING || sc == N2_SC_WALL || sc == N2_SC_STRUCT;
}
int phys_collect_walls(const N2Scene *s, float (*obst)[4], int *src,
                       float (*obz)[2], int max) {
    int nobst = 0;
    for (int i = 0; i < s->count && nobst < max; i++) {
        const N2Mesh *mesh=&s->meshes[i];
        if(n2_world_effect_only(mesh) || n2_world_body_disabled(mesh))continue;
        int sc = mesh->wall_verts || mesh->prop_id?N2_SC_WALL:mesh->scen;
        int baked_props=embedded_prop_mesh(mesh);
        int prop_check = 0;
        if (sc != N2_SC_NONE) {                 /* named: decide semantically */
            if (sc == N2_SC_TERRAIN && !baked_props) continue;
            /* props, trees and unclassified: let measured size decide, so a tree
               cluster or a big container still blocks but a trunk/pole does not.
               XS includes small roadside signs as well as large storefront
               signs; the measured footprint keeps only the latter solid. */
            if ((!scen_is_wall(sc) && !baked_props) ||
                (!mesh->prop_id && sc == N2_SC_STRUCT && !strncmp(s->meshes[i].sname,"XS_",3)))
                prop_check = 1;
        } else if (s->meshes[i].cat != N2_OTHER) continue;   /* unnamed fallback */
        if (s->meshes[i].nverts < 3) continue;
        float ox0=1e30f,oy0=1e30f,oz0=1e30f, ox1=-1e30f,oy1=-1e30f,oz1=-1e30f;
        int nv=mesh->wall_verts?mesh->wall_nverts:mesh->nverts;
        const float *verts=mesh->wall_verts?mesh->wall_verts:mesh->verts;
        for (int v=0;v<nv;v++){ const float *p=verts+v*5;
            if(p[0]<ox0)ox0=p[0]; if(p[0]>ox1)ox1=p[0];
            if(p[1]<oy0)oy0=p[1]; if(p[1]>oy1)oy1=p[1];
            if(p[2]<oz0)oz0=p[2]; if(p[2]>oz1)oz1=p[2]; }
        /* BUILDING/WALL/STRUCT are authored solid semantics, so their height
         * is not a classifier. In particular L4RA's XW_SANDSTONEBASE pieces
         * are only 0.548 m tall but have real 0.539 m vertical faces. Let the
         * geometric narrow phase distinguish those from a sub-0.30 m seam.
         * Keep the 2.5 m heuristic for props/unclassified meshes only. */
        if (!scen_is_wall(sc) && !baked_props && oz1-oz0 < WALL_MIN_HEIGHT) continue;
        /* Authored walls remain solid regardless of how long the mesh is. */
        if (!scen_is_wall(sc) && (ox1-ox0 > WALL_MAX_SPAN || oy1-oy0 > WALL_MAX_SPAN)) continue;
        if (prop_check) {   /* ponytail: thin street furniture passes through until dynamic knockdown exists */
            float sx = ox1-ox0, sy = oy1-oy0, smin = sx < sy ? sx : sy;
            if (smin < PROP_SOLID_SPAN) continue;
            /* A streetlight's arm widens its full AABB, but its car-height pole
               is narrow. Judge a prop by the first 3 m above its lowest point;
               keep the full span for meshes with too few base vertices. */
            float bx0=1e30f,by0=1e30f,bx1=-1e30f,by1=-1e30f;
            int nb=0;
            for (int v=0;v<s->meshes[i].nverts;v++) {
                const float *p=s->meshes[i].verts+v*5;
                if (p[2]>oz0+3.0f) continue;
                if (p[0]<bx0) bx0=p[0];
                if (p[0]>bx1) bx1=p[0];
                if (p[1]<by0) by0=p[1];
                if (p[1]>by1) by1=p[1];
                nb++;
            }
            if (nb>=4 && fminf(bx1-bx0,by1-by0)<PROP_SOLID_SPAN) continue;
        }
        obst[nobst][0]=ox0; obst[nobst][1]=oy0; obst[nobst][2]=ox1; obst[nobst][3]=oy1;
        if (obz) { obz[nobst][0]=oz0; obz[nobst][1]=oz1; }   /* same pass, already measured */
        if (src) src[nobst] = i;
        nobst++;
    }
    return nobst;
}

float phys_car_contacts(float carpos[3], float vel[2], float speed,
                        float heading, const float bb[6], float mass, AiCar *ais, int nai) {
    float pl=bb?0.5f*(bb[3]-bb[0]):2.2f;
    float pw=bb?0.5f*(bb[4]-bb[1]):1.0f;
    float ph=bb?bb[5]-bb[2]:1.6f;
    if(pl<1.0f)pl=2.2f;if(pw<0.5f)pw=1.0f;if(ph<1.0f)ph=1.6f;
    float pf[2]={cosf(heading),sinf(heading)},ps[2]={pf[1],-pf[0]};
    float thud = 0.0f;
    float inv=1.0f/(mass>0?mass:1.4f);
    /* Call once per live pair; both cars retain separation and momentum. */
    for (int k = 0; k < nai; k++) {
        float ah=ais[k].height>1.0f?ais[k].height:1.6f;
        if(carpos[2]+ph<ais[k].pos[2]+0.05f ||
           ais[k].pos[2]+ah<carpos[2]+0.05f)continue;
        float al=ais[k].half_length>1.0f?ais[k].half_length:2.2f;
        float aw=ais[k].half_width>0.5f?ais[k].half_width:1.0f;
        float af[2]={cosf(ais[k].head),sinf(ais[k].head)},as[2]={af[1],-af[0]};
        float dx = ais[k].pos[0]-carpos[0], dy = ais[k].pos[1]-carpos[1];
        const float axes[4][2]={{pf[0],pf[1]},{ps[0],ps[1]},
                                {af[0],af[1]},{as[0],as[1]}};
        float best=1e30f,nx=0,ny=0;
        int overlap=1;
        for(int a=0;a<4;a++) {
            float ux=axes[a][0],uy=axes[a][1];
            float dist=dx*ux+dy*uy;
            float pr=pl*fabsf(pf[0]*ux+pf[1]*uy)+
                     pw*fabsf(ps[0]*ux+ps[1]*uy);
            float ar=al*fabsf(af[0]*ux+af[1]*uy)+
                     aw*fabsf(as[0]*ux+as[1]*uy);
            float pen=pr+ar-fabsf(dist);
            if(pen<=0){overlap=0;break;}
            if(pen<best){best=pen;nx=ux*(dist>=0?1:-1);ny=uy*(dist>=0?1:-1);}
        }
        if(!overlap)continue;
        float other_inv=1.0f/(ais[k].mass>0?ais[k].mass:1.4f),sum=inv+other_inv;
        float move=(best+0.01f)/sum;
        carpos[0]-=nx*move*inv;carpos[1]-=ny*move*inv;
        ais[k].pos[0]+=nx*move*other_inv;ais[k].pos[1]+=ny*move*other_inv;
        float inward=(vel[0]-ais[k].vel[0])*nx+(vel[1]-ais[k].vel[1])*ny;
        if(inward>0) {
            float impulse=1.1f*inward/sum; /* low restitution: no pinball bounce */
            vel[0]-=impulse*inv*nx;vel[1]-=impulse*inv*ny;
            ais[k].vel[0]+=impulse*other_inv*nx;ais[k].vel[1]+=impulse*other_inv*ny;
        }
        ais[k].spd=ais[k].vel[0]*af[0]+ais[k].vel[1]*af[1];
        float s=fabsf(speed)/PHYS_MAXSPD;
        if(0.3f+s*0.5f>thud)thud=0.3f+s*0.5f;
    }
    return thud;
}

int phys_ai_overlap(const AiCar *a, const AiCar *b) {
    float pos[3]={a->pos[0],a->pos[1],a->pos[2]},vel[2]={0,0};
    float l=a->half_length>1.0f?a->half_length:2.2f;
    float w=a->half_width>0.5f?a->half_width:1.0f;
    float h=a->height>1.0f?a->height:1.6f;
    float bb[6]={-l,-w,0,l,w,h};
    AiCar other=*b;
    return phys_car_contacts(pos,vel,0,a->head,bb,a->mass,&other,1)>0;
}
