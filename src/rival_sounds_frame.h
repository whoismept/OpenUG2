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
}
