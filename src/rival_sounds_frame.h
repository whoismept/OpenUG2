/* Host-frame input for the other cars' sound: who is near, how fast its engine turns and whether it burns nitrous.
   Included in the frame after the poses are known. PROVENANCE[ENG-SOUND-01] */
{
    static char engine_of[32];   /* the player's own recording follows the car */
    if (strcmp(engine_of, carname)) {
        if (*engine_of) audio_player_car(adev, dataroot, carname);
        snprintf(engine_of, sizeof engine_of, "%s", carname);
    }
    AudioRival heard[AUDIO_RIVALS] = {{0}}; static int voice_gear[AUDIO_RIVALS];
    int quiet = pause_frame || pose_snap || intro_view || rh_is_open(replay) || pending_car >= 0 || pending_track >= 0 ||
        pr_is_open(postrace) || main_menu_is_open(main_menu) || shop_ui_is_open(shop_ui);
    int racers = 0;
    for (int k = 0; !quiet && k < nai; k++) {
        int event = world.city.race.active && ai_race, voice = event ? k : ai_traffic_is_racer(k) ? N_RACE_AI + racers++ : -1;
        if (voice < 0 || voice >= AUDIO_RIVALS || (event && k >= N_RACE_AI)) continue;
        const AiCar *a = &render_ais[k];
        const char *name = traffic[event ? ai_event_visual(k) : ai_traffic_visual(k)].name;
        if (!name[0] || !a->has_powertrain || (event && race_drivers[k].eliminated) || (!event && !traffic_routes[k].present)) continue;
        audio_rival_car(adev, dataroot, voice, name);
        float dx = a->pos[0] - render_player.pos[0], dy = a->pos[1] - render_player.pos[1], dz = a->pos[2] - render_player.pos[2];
        float far = sqrtf(dx * dx + dy * dy + dz * dz), mps = fabsf(a->spd) * PHYS_TICKRATE, near = fmaxf(1, far);
        const N2GearboxAttr *box = &a->powertrain.gearbox[0];
        AudioRival *r = &heard[voice];
        r->rpm = engine_voice_rpm(box->forward, box->gear_count, box->final_drive, a->tyre_radius, a->powertrain.idle_rpm,
            a->powertrain.redline_rpm, mps, &voice_gear[voice]);
        r->load = a->braking ? 0 : a->target_speed > a->spd + .5f / PHYS_TICKRATE || a->nos.active ? 1 : .35f;
        r->gain = engine_voice_gain(far) * (.16f + .5f * fminf(1, mps / 60));   /* as the player's own is mixed */
        r->pitch = engine_voice_doppler(-(dx * (a->vel[0] - vel[0]) + dy * (a->vel[1] - vel[1])) * PHYS_TICKRATE / near);
        r->nitrous = a->nos.active;
    }
    audio_rivals_input(adev, heard, AUDIO_RIVALS, quiet);
    /* the wind, the rain, passing traffic and the player's own turbo (ENV-SOUND-01) */
    const DrvCar *own = &g_stage1.drivetrain.car; char turbo[40]; int blown = turbo_fitted(own->torque_secondary, DRV_TORQUE_SAMPLES);
    float torque = 0; for (int i = 0; i < DRV_TORQUE_SAMPLES; i++) torque = fmaxf(torque, own->torque_primary[i]);
    turbo_bank_name(turbo, sizeof turbo, torque, shop_cam_is_suv(carname), g_dbg.perf_level[SHOP_PERF_TURBO]);
    audio_ambience_load(adev, dataroot, blown ? turbo : NULL);
    static TurboState blower; float load = g_engine.load;
    AudioAmbience air = { .mps = hypotf(vel[0], vel[1]) * PHYS_TICKRATE, .rain = g_dbg.rain_intensity };
    air.valve = turbo_step(&blower, blown ? turbo_blow(own->torque_secondary, DRV_TORQUE_SAMPLES, g_engine.target_rpm, own->idle_rpm, own->max_rpm, load) : 0,
        load, (float)fmin(frame_seconds, .1)) && blown;
    air.spin = blower.spin;
    g_turbo_fitted = blown;
    g_turbo_reading = turbo_reading(blower.spin, g_dbg.perf_level[SHOP_PERF_TURBO], load, (g_engine.target_rpm - own->idle_rpm) / fmaxf(1, own->max_rpm - own->idle_rpm));
    float close[2] = { 0, 0 };
    for (int k = 0; !quiet && !world.city.race.active && k < nai; k++) {
        if (ai_traffic_is_racer(k) || !traffic_routes[k].present) continue;
        const AiCar *a = &render_ais[k];
        float dx = a->pos[0] - render_player.pos[0], dy = a->pos[1] - render_player.pos[1], far = hypotf(dx, dy);
        float gain = engine_voice_gain(far) * fminf(1, .3f + fabsf(a->spd) * PHYS_TICKRATE / 20);
        float pitch = engine_voice_doppler(-(dx * (a->vel[0] - vel[0]) + dy * (a->vel[1] - vel[1])) * PHYS_TICKRATE / fmaxf(1, far));
        int at = gain > close[0] ? 0 : gain > close[1] ? 1 : -1;
        if (at == 0) { close[1] = close[0]; air.car[1].gain = air.car[0].gain; air.car[1].pitch = air.car[0].pitch; }
        if (at >= 0) { close[at] = gain; air.car[at].gain = gain; air.car[at].pitch = pitch; }
    }
    audio_ambience_input(adev, quiet ? NULL : &air);
}
